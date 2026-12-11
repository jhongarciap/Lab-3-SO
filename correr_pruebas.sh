#!/usr/bin/env bash
# Corre todo el laboratorio y guarda los resultados en la carpeta evidencias/
#   ./correr_pruebas.sh          -> con lock
#   ./correr_pruebas.sh sinlock  -> sin lock (para ver el error)
# Sirve con docker (Windows) o con podman (Mac).
set -e
cd "$(dirname "$0")"

# usar docker si esta instalado, si no podman
if command -v docker >/dev/null 2>&1; then CE=docker; else CE=podman; fi
COMPOSE="$CE compose"

# ver si se pidio con lock o sin lock
MODO=${1:-conlock}
if [ "$MODO" = "sinlock" ]; then LOCK=0; else LOCK=1; fi
OUT=evidencias/$MODO
mkdir -p "$OUT"

echo ">> Limpiando corrida anterior"
$COMPOSE down -v >/dev/null 2>&1 || true

echo ">> Levantando db + init + 5 workers (USAR_LOCK=$LOCK)"
# se cambia USAR_LOCK en los 5 workers sin tocar el docker-compose.yml
cat > /tmp/lab3-override.yml <<EOF
services:
  worker1: { environment: { USAR_LOCK: "$LOCK" } }
  worker2: { environment: { USAR_LOCK: "$LOCK" } }
  worker3: { environment: { USAR_LOCK: "$LOCK" } }
  worker4: { environment: { USAR_LOCK: "$LOCK" } }
  worker5: { environment: { USAR_LOCK: "$LOCK" } }
EOF
COMPOSE="$COMPOSE -f docker-compose.yml -f /tmp/lab3-override.yml"
$COMPOSE up --build -d

echo ">> Capturando estado de los contenedores mientras corren"
# se guarda el estado 4 veces, una por segundo (los workers acaban rapido)
rm -f "$OUT/ps.txt"
for i in 1 2 3 4; do
  { echo "=== $(date +%T) ==="; $CE ps -a --filter name=laboratorio3so; echo; } >> "$OUT/ps.txt"
  sleep 1
done

echo ">> Esperando a que terminen los 5 workers"
$CE wait $($CE ps -aq --filter name=laboratorio3so.worker) > /dev/null

$COMPOSE logs --no-color --timestamps worker1 worker2 worker3 worker4 worker5 > "$OUT/logs_workers.txt"
$COMPOSE logs --no-color init > "$OUT/logs_init.txt"

echo ">> Verificando la base de datos"
$CE exec -i $($CE ps -q --filter name=laboratorio3so.db) psql -U postgres -d laboratorio < db/verificar.sql > "$OUT/verificar.txt"

# la carpeta compartida no se ve directo desde el computador,
# asi que se abre con un contenedor pequeño y se copia lo que tiene
echo ">> Copiando archivos compartidos"
$CE run --rm -v laboratorio3so_compartido:/c docker.io/library/debian:bookworm-slim \
    sh -c "echo '--- contador.txt ---'; cat /c/contador.txt; echo '--- resultados.log ---'; cat /c/resultados.log" \
    > "$OUT/archivos_compartidos.txt"

echo
cat "$OUT/verificar.txt"
echo "Contador global final: $(sed -n 2p "$OUT/archivos_compartidos.txt")  (esperado 100)"
echo
echo ">> Evidencia guardada en $OUT/"
echo ">> Para apagar todo: $CE compose down -v"
