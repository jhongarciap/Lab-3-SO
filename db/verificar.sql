-- ============================================================
-- Consultas para verificar que todo salio bien (evidencia)
-- Uso: podman exec -i <contenedor_db> psql -U postgres -d laboratorio < db/verificar.sql
-- ============================================================

-- 1. Estado final de la tabla input (deberian estar los 100 en processed)
SELECT status, COUNT(*) FROM input GROUP BY status;

-- 2. Total de resultados (deberia ser 100)
SELECT COUNT(*) AS total_resultados FROM result;

-- 3. Duplicados: inputs procesados mas de una vez (deberia salir vacio)
SELECT input_id, COUNT(*) FROM result GROUP BY input_id HAVING COUNT(*) > 1;

-- 4. Perdidos: inputs que no tienen resultado (deberia salir vacio)
SELECT i.id FROM input i LEFT JOIN result r ON r.input_id = i.id WHERE r.id IS NULL;

-- 5. Ids del result: no se repiten y el autoincremental lo dio la BD
SELECT MIN(id), MAX(id), COUNT(DISTINCT id) FROM result;

-- 6. Cuantas tareas hizo cada contenedor (reparto del trabajo)
SELECT split_part(worker_identifier, '-', 1) AS contenedor, COUNT(*)
FROM result GROUP BY 1 ORDER BY 1;

-- 7. Inserciones intercaladas: los primeros 20 resultados en orden de id
--    se ve que los workers se van turnando (evidencia de concurrencia)
SELECT id, input_id, worker_identifier, date FROM result ORDER BY id LIMIT 20;
