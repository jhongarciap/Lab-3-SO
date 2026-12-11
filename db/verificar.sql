-- Consultas para revisar que todo salio bien despues de correr los workers

-- 1. Como quedaron las tareas (deberian estar las 100 en processed)
SELECT status, COUNT(*) FROM input GROUP BY status;

-- 2. Cuantos resultados hay (deberian ser 100)
SELECT COUNT(*) AS total_resultados FROM result;

-- 3. Tareas guardadas mas de una vez (no deberia salir nada)
SELECT input_id, COUNT(*) FROM result GROUP BY input_id HAVING COUNT(*) > 1;

-- 4. Tareas que se quedaron sin resultado (no deberia salir nada)
SELECT i.id FROM input i LEFT JOIN result r ON r.input_id = i.id WHERE r.id IS NULL;

-- 5. Los ids de los resultados: del 1 al 100 y sin repetirse
SELECT MIN(id), MAX(id), COUNT(DISTINCT id) FROM result;

-- 6. Cuantas tareas hizo cada contenedor
SELECT split_part(worker_identifier, '-', 1) AS contenedor, COUNT(*)
FROM result GROUP BY 1 ORDER BY 1;

-- 7. Los primeros 20 resultados: se ve que los workers se van turnando
SELECT id, input_id, worker_identifier, date FROM result ORDER BY id LIMIT 20;
