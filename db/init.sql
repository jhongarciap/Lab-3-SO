-- ============================================================
-- Laboratorio 3 - Sistemas Operativos
-- Script de creacion de tablas y datos iniciales
-- Lo ejecuta el contenedor "init" una sola vez antes de los workers
-- ============================================================

-- Si ya existian (por una corrida anterior) las borramos para empezar limpio
DROP TABLE IF EXISTS result;
DROP TABLE IF EXISTS input;

-- Tabla de entrada: las "tareas" que los workers deben procesar
CREATE TABLE input (
    id          SERIAL PRIMARY KEY,
    description TEXT NOT NULL,
    status      VARCHAR(20) DEFAULT 'pending'   -- pending, in_process, processed
);

-- Tabla de resultados: aqui escriben TODOS los workers al tiempo
-- El id es SERIAL => el autoincremental lo maneja Postgres, no nosotros
CREATE TABLE result (
    id                SERIAL PRIMARY KEY,
    input_id          INT REFERENCES input(id),
    worker_identifier VARCHAR(50) NOT NULL,
    result            TEXT NOT NULL,
    date              TIMESTAMP DEFAULT CURRENT_TIMESTAMP
);

-- Para asegurar que un mismo input no quede procesado dos veces
-- (si por error dos workers tomaran el mismo, la BD rechaza el segundo)
ALTER TABLE result ADD CONSTRAINT result_input_unico UNIQUE (input_id);

-- Insertamos 100 registros de prueba, todos en 'pending'
INSERT INTO input (description)
SELECT 'tarea numero ' || i || ' - texto de prueba para procesar'
FROM generate_series(1, 100) AS i;

-- Mostramos cuantos quedaron
SELECT status, COUNT(*) FROM input GROUP BY status;
