# Laboratorio 3 - Concurrencia con contenedores

Sistemas Operativos — Jhon Alejandro García Pareja y David Felipe Tovar Zurita

5 contenedores procesan al mismo tiempo 100 tareas de una base de datos Postgres, guardan los resultados en una tabla común y escriben en un archivo compartido sin pisarse.

Funciona en Windows (con WSL y Docker) y en Mac (con Podman).

## Archivos

- `docker-compose.yml`: levanta la base de datos, el contenedor que crea las tablas y los 5 workers.
- `db/init.sql`: crea las tablas y mete las 100 tareas.
- `db/verificar.sql`: revisa que no haya tareas repetidas ni perdidas.
- `worker/worker.cpp`: el programa de cada worker.
- `correr_pruebas.sh`: corre todo y guarda los resultados en `evidencias/`.

## Instalar

**Windows (dentro de WSL):**

```bash
sudo apt install -y docker.io docker-compose-v2
```

**Mac:**

```bash
brew install podman podman-compose
podman machine init
podman machine start
```

## Correr

```bash
./correr_pruebas.sh           # con lock
./correr_pruebas.sh sinlock   # sin lock, para ver el error
```

Con lock, el contador del archivo compartido termina en 100. Sin lock termina en menos, porque los contenedores se pisan entre ellos.

Para apagar todo:

```bash
docker compose down -v    # en Mac: podman compose down -v
```
