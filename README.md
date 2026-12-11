# Laboratorio 3 - Concurrencia con contenedores

Sistemas Operativos — Jhon Alejandro García Pareja y David Felipe Tovar Zurita

Sistema con 5 contenedores *worker* escritos en C++ que procesan al mismo tiempo las tareas de una tabla de Postgres, guardan resultados en una tabla común y escriben en un archivo compartido sin pisarse entre ellos.

## Estructura

```
docker-compose.yml      -> levanta db + init + worker1..worker5
db/init.sql             -> crea las tablas input y result, inserta 100 tareas
db/verificar.sql        -> consultas para comprobar que no hubo duplicados ni perdidas
worker/worker.cpp       -> programa del worker (hilos, mutex, semaforo, flock y patron Singleton)
worker/Dockerfile       -> compila el worker con g++
correr_pruebas.sh       -> corre todo y guarda la evidencia (docker o podman)
evidencias/             -> salidas guardadas de las ejecuciones
INFORME.md              -> informe tecnico
```

## Cómo ejecutarlo

Somos dos integrantes con entornos distintos, así que hay dos opciones: **Windows con WSL2 + Docker** y **macOS + Podman**. Los comandos son iguales en los dos; solo cambia `docker` por `podman`.

### Instalación

**Opción A: Windows (WSL2 con Ubuntu) + Docker**

```bash
sudo apt update
sudo apt install -y docker.io docker-compose-v2
sudo usermod -aG docker $USER     # para usar docker sin sudo
```

Después cerrar la terminal (o hacer `wsl --shutdown` desde PowerShell) y volver a entrar. Para comprobar: `docker run --rm hello-world`.

**Opción B: macOS + Podman**

```bash
brew install podman podman-compose
podman machine init
podman machine start
```

Para comprobar: `podman run --rm hello-world`. En Mac los contenedores corren dentro de la máquina virtual de Podman (`podman machine`), así que debe estar encendida antes de correr el laboratorio.

### Forma rápida (genera la evidencia sola)

Funciona igual en las dos opciones: el script usa `docker` si existe y si no usa `podman`.

```bash
./correr_pruebas.sh           # con flock    -> evidencias/conlock/
./correr_pruebas.sh sinlock   # sin flock    -> evidencias/sinlock/
```

Guarda `ps.txt` (contenedores corriendo al tiempo), `logs_workers.txt`, `verificar.txt` y `archivos_compartidos.txt`.

### Forma manual

En la tabla, `<ce>` es `docker` (WSL) o `podman` (Mac):

| Paso | WSL + Docker | Mac + Podman |
|---|---|---|
| Levantar todo | `docker compose up --build` | `podman compose up --build` |
| Ver los contenedores al mismo tiempo (en otra terminal) | `docker ps` | `podman ps` |
| Apagar y borrar todo | `docker compose down -v` | `podman compose down -v` |

Cuando terminen los workers, verificar los resultados:

```bash
<ce> exec -i $(<ce> ps -qf name=laboratorio3so.db) psql -U postgres -d laboratorio < db/verificar.sql
```

Ver el archivo compartido que escribieron los 5 contenedores:

```bash
<ce> run --rm -v laboratorio3so_compartido:/c docker.io/library/debian:bookworm-slim \
    sh -c "cat /c/contador.txt; cat /c/resultados.log"
```

En Mac el volumen vive dentro de la máquina virtual de Podman, por eso se lee montándolo en un contenedor y no directamente desde el disco.

## Experimento: quitar el lock del archivo

Lo más fácil es `./correr_pruebas.sh sinlock`. A mano: en `docker-compose.yml` cambiar `USAR_LOCK: "1"` por `USAR_LOCK: "0"` y volver a correr. El `contador.txt` debería terminar en 100, pero sin `flock` queda en un número menor porque varios contenedores leen el mismo valor y se pisan (condición de carrera).
