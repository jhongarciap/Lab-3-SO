```
CONCURRENCIA CON CONTENEDORES.
```

```
Temas a evaluar: Diseñar un sistema concurrente usando múltiples
contenedores, donde cada contenedor debe:
```

- `Leer un conjunto de datos diferente desde una fuente persistente.` 

- `Procesar los datos de manera independiente.` 

- `Escribir los resultados en una base de datos compartida.` 

- `Generar registros con identificador único autoincremental.` 

- `Escribir en un sistema de archivos compartido por los contenedores.` 

# **`Objetivo general:`** 

```
Evaluar la comprensión sobre los conceptos de concurrencia,
exclusión mutua, sincronización, condiciones de carrera y
consistencia de datos, mediante ejecución simultánea de múltiples
contenedores que comparten recursos en común.
```

# **`Objetivos específicos:`** 

- `Desplegar múltiples contenedores en ejecución concurrente.` 

- `Leer entradas distintas para cada contenedor desde una base de datos o archivo.` 

- `Coordinar escrituras concurrentes sobre una misma base de datos.` 

- `Garantizar que cada inserción tenga un identificador único autoincremental.` 

- `Identificar riesgos de concurrencia en BD y sistema de` 

   - `archivos.` 

- `Proponer mecanismos para evitar corrupción, duplicidad o inconsistencias.` 

# **`Escenarios del problema`** 

```
Se requiere implementar un sistema distribuido en contenedores donde
varios trabajadores (workers) ejecutan tareas al mismo tiempo.
Cada worker debe:
```

- `Obtener un lote de datos distinto.` 

- `Procesar el lote.` 

- `Registrar el resultado en una tabla común de base de datos.` 

- `Evitar problemas de consistencia de datos.` 

- `Todos los contenedores trabajan con la misma base de datos.` 

   - `Se debe asegurar que no hayan registros duplicados.` 

   - `Colisiones de escritura.` 

   - `Corrupción de datos.` 

   - `Pérdida de registros.` 

# **`Requisitos funcionales:`** 

`1.` _`Múltiples contenedores`_ `:` 

   - `El sistema debe levantar al menos 5 contenedores de manera simultánea, cada contenedor representará un trabajador concurrente.` 

`2.` _`Entradas distintas por contenedor`_ `:` 

```
Cada contenedor debe leer datos diferentes desde la base de
datos, para esto se debe crear una tabla con un conjunto de
registros de prueba con la siguiente estructura:
```

   - `id` 

   - `description` 

   - `status (pending, in_process, processed)` 

_`3. Escrituras concurrentes en base de datos:`_ 

```
Todos los contenedores deben insertar resultados en una tabla
común. Cada inserción debe tener los siguientes registros:
```

   - `id (autoincremental)` 

   - `referencia al contenedor que procesó el dato.` 

   - `marca de tiempo.` 

   - `dato procesado o resultado.` 

`4.` _`Evidencia de concurrencia:`_ 

```
Debe mostrar que los contenedores trabajan simultáneamente con
timestamps,inserciones intercaladas a la base de datos, logs
concurrentes y capturas de los estados de los contenedores
ejecutándose al mismo tiempo.
```

_`5. Arquitectura propuesta:`_ 

   - `Docker/Podman compose.` 

   - `Base de datos Postgres o MySQL` 

   - `N-contenedores workers.` 

   - `Un contenedor que inicialice los datos de la base de datos.` 

_`6. Base de datos:`_ 

```
Se recomienda usar postgres sql, ya que permite mostrar muy
bien la concurrencia, bloque y transacciones:
```

 CREATE TABLE input ( id SERIAL PRIMARY KEY, description TEXT NOT NULL, status VARCHAR(20) DEFAULT 'pending' ); 

CREATE TABLE result ( id SERIAL PRIMARY KEY, input_id INT REFERENCES input(id), worker_identifier VARCHAR(50) NOT NULL, result TEXT NOT NULL, date TIMESTAMP DEFAULT CURRENT_TIMESTAMP ); 

Se debe evitar que varios contenedores lean el mismo registro pendiente, dado que al tener varios contenedores concurrentes podrían leer el mismo registro si no se tiene un control. 

 BEGIN; 

SELECT id, description FROM input 

WHERE status = 'pedning' ORDER BY id LIMIT 1 FOR UPDATE SKIP LOCKED; 

-- luego marcar como en_proceso o procesado 

COMMIT; 

Debe también garantizar que cada contenedor tome datos diferente sin interferir en el proceso de otro contenedor ni leer manualmente el último registro y sumar uno, ya que esto puede producir condiciones de carrera. 

# **Solución esperada:** 

Dejar el autoincremental a cargo de la base de datos. 

Los estudiantes deben usar flock, locks de aplicación, semáforos, mutex con el lenguaje de programación que lo soporte y escrituras atómicas cortas. 

# **Entregables:** 

- Código fuente en github. 

- Archivo docker-compose.yml. 

- Script de creación de tablas de tablas e inserción de datos iniciales. 

- Evidencia de ejecución. 

- Informe técnico 

# **Informe técnico:** 

Debe incluir: 

- Arquitectura del sistema. 

- Explicación de cómo se reparte el trabajo entre contenedores. 

- Mecanismo usado para evitar condiciones de carrera. 

- Manejo autoincremental de la BD. 

- Manejo de la concurrencia sobre la base de datos. 

- Resultados obtenidos 

- Dificultades encontradas. 

# **Criterios de evaluación:** 

- Despliegue de contenedores **20%** 

- Lectura concurrente sobre la base de datos **20%** 

- Escrituras concurrentes a la base de datos **20%** 

- Análisis de concurrencia **20%** 

- Uso explícito de locks **20%** 

El estudiante tiene la plena libertad de usar el lenguaje de programación que desee siempre y cuando cumpla con los requisitos solicitados. 

