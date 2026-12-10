# Laboratorio 3 - Concurrencia con contenedores

Sistemas Operativos — Jhon Alejandro García Pareja y David Felipe Tovar Zurita

Sistema con 5 contenedores *worker* escritos en C++ que procesan al mismo tiempo las tareas de una tabla de Postgres, guardan resultados en una tabla común y escriben en un archivo compartido sin pisarse entre ellos.

## Estructura

```
docker-compose.yml      -> levanta db + init + worker1..worker5
db/init.sql             -> crea las tablas input y result, inserta 100 tareas
db/verificar.sql        -> consultas para comprobar que no hubo duplicados ni perdidas
worker/worker.cpp       -> programa del worker (pthreads, mutex, semaforo, flock, libpq)
worker/Dockerfile       -> compila el worker con g++
INFORME.md              -> informe tecnico
evidencias/             -> salidas guardadas de las ejecuciones
```

## Cómo ejecutarlo

Se necesita Docker o Podman con compose (`brew install podman-compose` en Mac).

```bash
podman compose up --build
```

(con Docker es igual: `docker compose up --build`)

En otra terminal, mientras corre, ver los contenedores vivos al mismo tiempo:

```bash
podman ps
```

Cuando terminen los workers, verificar los resultados:

```bash
podman exec -i $(podman ps -qf name=db) psql -U postgres -d laboratorio < db/verificar.sql
```

Ver el archivo compartido que escribieron los 5 contenedores:

```bash
podman run --rm -v laboratorio3so_compartido:/c debian:bookworm-slim sh -c "cat /c/contador.txt; cat /c/resultados.log"
```

(el nombre del volumen sale con `podman volume ls`)

Para apagar y borrar todo:

```bash
podman compose down -v
```

## Experimento: quitar el lock del archivo

En `docker-compose.yml` cambiar `USAR_LOCK: "1"` por `USAR_LOCK: "0"` y volver a correr. El `contador.txt` debería terminar en 100, pero sin `flock` queda en un número menor porque varios contenedores leen el mismo valor y se pisan (condición de carrera).
