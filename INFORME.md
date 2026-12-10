# Informe técnico — Laboratorio 3: Concurrencia con contenedores

**Materia:** Sistemas Operativos
**Integrantes:** Jhon Alejandro García Pareja, David Felipe Tovar Zurita
**Lenguaje:** C++ (pthreads + libpq)  **Base de datos:** PostgreSQL 16  **Orquestación:** Podman/Docker compose

---

## 1. Arquitectura del sistema

```
                    +------------------------+
                    |   db (PostgreSQL 16)   |
                    |  tablas: input, result |
                    +-----------^------------+
                                |  (conexiones TCP, una por hilo)
   +---------+---------+--------+--+---------+---------+
   |         |         |           |         |         |
 init    worker1   worker2     worker3   worker4   worker5
 (psql)  3 hilos   3 hilos     3 hilos   3 hilos   3 hilos
   |         |         |           |         |         |
   +---------+---------+-----+-----+---------+---------+
                             |
                 volumen "compartido" (/compartido)
                 contador.txt  y  resultados.log
```

Contenedores (7 en total):

| Contenedor | Qué hace |
|---|---|
| `db` | Postgres. Es la base de datos compartida por todos. |
| `init` | Corre `db/init.sql` con `psql`: crea las tablas, inserta 100 tareas en `pending` y limpia los archivos compartidos. Luego se apaga. |
| `worker1` … `worker5` | Nuestro programa en C++. Cada uno crea 3 hilos, entonces hay **15 trabajadores concurrentes** en total. |

El orden de arranque lo controla el compose: `init` espera a que `db` esté sano (*healthcheck*) y los 5 workers esperan a que `init` termine bien (`service_completed_successfully`). Así los 5 workers arrancan prácticamente al mismo tiempo y compiten por las mismas tareas.

Recursos compartidos (donde puede haber problemas de concurrencia):

1. La tabla `input` (todos leen de ella y cambian el `status`).
2. La tabla `result` (todos insertan en ella).
3. Los archivos `/compartido/contador.txt` y `/compartido/resultados.log` (todos escriben en ellos).
4. Dentro de cada contenedor: la variable `tareas_procesadas` y la salida por pantalla (compartidas entre los 3 hilos).

## 2. Cómo se reparte el trabajo entre contenedores

No repartimos las tareas "a mano" (por ejemplo worker1 = ids 1–20, worker2 = 21–40...). En vez de eso cada hilo, cuando está libre, **le pide a la base de datos la siguiente tarea pendiente que nadie más tenga bloqueada**. Es como una cola de trabajo: el que esté desocupado toma la siguiente. Esto hace que el reparto se balancee solo: si un worker es más lento, simplemente toma menos tareas.

Cada hilo hace este ciclo hasta que ya no queden tareas:

1. **Tomar tarea** (transacción corta): `SELECT ... FOR UPDATE SKIP LOCKED`, cambiar a `in_process`, `COMMIT`.
2. **Procesar** (fuera de la BD): pasar la descripción a mayúsculas y contar vocales, más un `usleep` aleatorio de 0.1–0.5 s para simular trabajo.
3. **Guardar** (transacción corta): `INSERT INTO result ... RETURNING id` y cambiar la tarea a `processed`, `COMMIT`.
4. **Archivo compartido**: aumentar el contador global y escribir una línea en el log, con `flock`.

Así la tarea pasa por los tres estados que pide el enunciado: `pending → in_process → processed`.

## 3. Mecanismos usados para evitar condiciones de carrera

Usamos un mecanismo distinto para cada recurso compartido, según lo visto en clase:

### 3.1 Lock de fila en Postgres: `FOR UPDATE SKIP LOCKED` (tabla input)

```sql
BEGIN;
SELECT id, description FROM input
WHERE status = 'pending'
ORDER BY id LIMIT 1
FOR UPDATE SKIP LOCKED;
UPDATE input SET status = 'in_process' WHERE id = $1;
COMMIT;
```

- `FOR UPDATE` hace un *acquire* del lock de esa fila: ningún otro puede modificarla hasta el `COMMIT` (*release*). Es la misma idea de `lock()` / región crítica / `unlock()` de la clase de Locks, pero el lock lo maneja la base de datos.
- `SKIP LOCKED` hace que si otro worker ya tiene esa fila bloqueada, en vez de quedarse esperando (como un spin o un sleep), la **salta** y toma la siguiente libre. Por eso nunca dos workers toman la misma tarea y tampoco se quedan esperando.
- Sin esto, dos workers podrían hacer el `SELECT` al mismo tiempo, ver la misma fila en `pending` y procesarla los dos (duplicado). Es la misma condición de carrera de `counter = counter + 1`: leer, decidir y escribir no es atómico.

### 3.2 Transacciones (escrituras atómicas cortas)

El `INSERT` del resultado y el `UPDATE` a `processed` van en **la misma transacción**. O quedan los dos o no queda ninguno (si algo falla hacemos `ROLLBACK`). Así nunca queda un resultado guardado con la tarea todavía en `in_process`, ni al revés. Las transacciones son cortas a propósito: el procesamiento (lo lento) se hace **fuera** de la transacción, para no tener filas bloqueadas mucho tiempo.

### 3.3 Restricción `UNIQUE (input_id)` en result

Es una segunda línea de defensa: aunque por algún error dos hilos intentaran guardar el resultado de la misma tarea, la base de datos rechaza el segundo `INSERT`. Garantiza que no haya duplicados.

### 3.4 `flock()` para el archivo compartido (entre contenedores)

Los contenedores son **procesos distintos**, cada uno con su propio espacio de direcciones, entonces un `pthread_mutex` no sirve entre ellos (la variable del mutex no se comparte). Lo que sí comparten es el sistema de archivos, así que usamos `flock()`, que es un lock que lleva el **kernel** sobre el archivo:

```cpp
int fd = open("/compartido/contador.txt", O_RDWR | O_CREAT, 0666);
flock(fd, LOCK_EX);          // acquire: si otro contenedor lo tiene, el proceso se DUERME
leer valor; valor = valor + 1; escribir valor;   // región crítica
flock(fd, LOCK_UN);          // release
close(fd);
```

`flock` no hace *spin*: el proceso que espera queda bloqueado (dormido) por el sistema operativo hasta que se libere, como el lock con cola (`park()`/`unpark()`) visto en clase.

`contador.txt` es literalmente el ejemplo de la clase de concurrencia (`counter = counter + 1`) pero entre contenedores: leer, sumar y escribir son tres pasos separados. Si quitamos el lock (`USAR_LOCK=0`) dos contenedores leen el mismo número y uno "pisa" al otro, así que el contador termina en menos de 100 (ver sección 6).

Para `resultados.log` también usamos `flock` y además abrimos con `O_APPEND` y escribimos la línea completa con **un solo `write()` corto**, para que las líneas de distintos contenedores no queden mezcladas.

### 3.5 `pthread_mutex` dentro de cada contenedor

Cada contenedor tiene 3 hilos que comparten memoria (código y heap, cada uno con su propio stack). Dos cosas son región crítica:

```cpp
pthread_mutex_lock(&mutex_contador);
tareas_procesadas = tareas_procesadas + 1;   // variable global compartida
pthread_mutex_unlock(&mutex_contador);
```

Es el "contador con lock" de la clase de estructuras de datos basadas en locks. También usamos otro mutex (`mutex_pantalla`) para que los `printf` de dos hilos no salgan mezclados.

### 3.6 Semáforo `sem_t` para limitar el acceso a la BD

```cpp
sem_init(&sem_bd, 0, 2);   // como máximo 2 hilos del contenedor en la BD a la vez
sem_wait(&sem_bd);
   ... transacción ...
sem_post(&sem_bd);
```

Usamos un **semáforo contador** (no binario) inicializado en 2. Con 3 hilos por contenedor, como máximo 2 pueden estar haciendo una transacción al mismo tiempo; el tercero se duerme en `sem_wait` hasta que alguno haga `sem_post`. Esto limita la carga sobre la base de datos (5 contenedores × 2 = máximo 10 transacciones simultáneas).

### Resumen

| Recurso compartido | Entre quiénes | Mecanismo |
|---|---|---|
| Fila de la tabla `input` | todos los hilos de todos los contenedores | `SELECT ... FOR UPDATE SKIP LOCKED` + transacción |
| Tabla `result` | todos | transacción (`BEGIN/COMMIT/ROLLBACK`), `SERIAL`, `UNIQUE(input_id)` |
| `contador.txt`, `resultados.log` | procesos de distintos contenedores | `flock(LOCK_EX)` + `write` corto con `O_APPEND` |
| `tareas_procesadas`, pantalla | hilos del mismo contenedor | `pthread_mutex_t` |
| Conexiones activas a la BD | hilos del mismo contenedor | semáforo `sem_t` (valor 2) |

## 4. Manejo del autoincremental en la BD

El `id` de `result` es `SERIAL`, o sea que Postgres lo saca de una **secuencia** (`nextval`). Nosotros nunca calculamos el id: el `INSERT` no lo manda, y con `RETURNING id` la base de datos nos dice cuál nos tocó.

Lo que **no** hicimos (y por qué):

```sql
-- MAL: condición de carrera
SELECT MAX(id) + 1 FROM result;   -- worker1 lee 41,  worker2 también lee 41
INSERT INTO result (id, ...) VALUES (41, ...);   -- los dos intentan insertar 41
```

Entre el `SELECT` y el `INSERT` otro worker puede leer el mismo máximo, y los dos generan el mismo id (choque de llave primaria o registro perdido). Es otra vez el problema de leer–modificar–escribir no atómico. `nextval` en cambio es **atómico** dentro de Postgres (parecido a la instrucción *fetch-and-add* del ticket lock: cada quien recibe un número distinto y no se repite).

Detalle: si una transacción hace `ROLLBACK`, el número de la secuencia que alcanzó a tomar no se devuelve, así que pueden quedar "huecos" en los ids. Eso es normal y no es un error; lo importante es que **nunca se repiten**.

## 5. Manejo de la concurrencia sobre la base de datos

- **Lecturas concurrentes**: los 15 hilos hacen el mismo `SELECT` al tiempo, pero gracias a `FOR UPDATE SKIP LOCKED` cada uno recibe una fila diferente. Ninguno se bloquea esperando a otro.
- **Escrituras concurrentes**: los 15 hilos insertan en `result` al tiempo. Postgres maneja la concurrencia con MVCC y locks internos; nosotros solo nos aseguramos de que cada transacción sea corta y atómica, y de no generar ids a mano.
- **Una conexión por hilo**: la conexión de libpq (`PGconn`) no se debe compartir entre hilos, así que cada hilo abre la suya.
- **Riesgos que identificamos y cómo los evitamos**:

| Riesgo | Qué pasaría | Cómo lo evitamos |
|---|---|---|
| Dos workers toman la misma tarea | Resultado duplicado | `FOR UPDATE SKIP LOCKED` + `UNIQUE(input_id)` |
| Ids repetidos | Choque de PK / registros perdidos | `SERIAL` (secuencia de la BD), nunca `MAX(id)+1` |
| Resultado guardado pero tarea no marcada (o al revés) | Datos inconsistentes | `INSERT` + `UPDATE` en la misma transacción, `ROLLBACK` si falla |
| Dos contenedores escriben el archivo a la vez | Contador mal / líneas mezcladas | `flock` + `write` corto con `O_APPEND` |
| Hilos del mismo contenedor modifican el contador | Contador local mal | `pthread_mutex` |
| Transacciones largas | Filas bloqueadas mucho tiempo | el procesamiento se hace fuera de la transacción |

## 6. Resultados obtenidos

> Las salidas completas están en la carpeta `evidencias/`.

**Ejecución con locks (`USAR_LOCK=1`):**

- Los 5 contenedores worker aparecen en `podman ps` al mismo tiempo en estado *Up* (captura `evidencias/`).
- En los logs (`podman compose up`) se ven líneas de `worker1-h0`, `worker4-h2`, `worker2-h1`... intercaladas, con timestamps de milisegundos casi iguales → los contenedores trabajan simultáneamente.
- Resultado de `db/verificar.sql`:
  - `input`: 100 en `processed`, 0 en `pending` / `in_process`.
  - `result`: 100 registros, 100 ids distintos.
  - Duplicados: ninguno. Perdidos: ninguno.
  - Los primeros 20 registros de `result` ordenados por id están hechos por workers distintos (inserciones intercaladas).
  - Reparto por contenedor: aproximadamente 20 tareas cada uno (varía en cada corrida por el tiempo aleatorio).
- `contador.txt` termina en **100**.

**Ejecución sin flock (`USAR_LOCK=0`):**

- La base de datos sigue bien (100 resultados, sin duplicados) porque los locks de la BD siguen activos.
- Pero `contador.txt` termina en un valor **menor a 100** y en `resultados.log` aparecen valores de `contador_global` repetidos: dos contenedores leyeron el mismo número y uno sobrescribió al otro. Esa es la condición de carrera que el `flock` evita.

## 7. Dificultades encontradas

- **Orden de arranque**: al principio los workers arrancaban antes de que Postgres estuviera listo y fallaba la conexión. Lo solucionamos con el `healthcheck` de la BD, el `depends_on` con condiciones en el compose y además reintentos de conexión en el código.
- **Mutex vs. flock**: pensábamos usar un `pthread_mutex` para el archivo compartido, pero entendimos que el mutex solo sirve entre hilos del mismo proceso. Entre contenedores (procesos distintos) hay que usar un lock del sistema operativo como `flock`.
- **Conexión por hilo**: libpq no permite usar la misma conexión desde varios hilos a la vez, así que cada hilo abre su propia conexión.
- **Tareas en `in_process`**: si un contenedor se cae justo después de tomar una tarea, esa tarea queda en `in_process` para siempre. En este laboratorio no pasa, pero una mejora sería guardar la hora en que se tomó y devolverla a `pending` si pasa mucho tiempo.
- **Ver la condición de carrera**: con escrituras tan rápidas a veces no se notaba el error sin lock; agregamos un `usleep` corto dentro de la región crítica del contador para que la carrera sea más fácil de observar.
- **Espacio y entorno**: en Mac Podman corre dentro de una máquina virtual, y el volumen compartido vive dentro de ella; para ver los archivos hay que montarlo en un contenedor (ver README).
