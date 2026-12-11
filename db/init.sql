-- Laboratorio 3 - Sistemas Operativos
-- Crea las tablas y mete las 100 tareas. Lo corre el contenedor "init" antes de los workers.

-- Si quedaron tablas de una corrida anterior, se borran para empezar de cero
DROP TABLE IF EXISTS result;
DROP TABLE IF EXISTS input;

-- Tabla de tareas: lo que los workers tienen que hacer
CREATE TABLE input (
    id          SERIAL PRIMARY KEY,             -- 1, 2, 3... lo pone la base de datos
    description TEXT NOT NULL,                  -- el texto de la tarea
    status      VARCHAR(20) DEFAULT 'pending'   -- pending, in_process o processed
);

-- Tabla de resultados: aqui guardan los 5 workers
CREATE TABLE result (
    id                SERIAL PRIMARY KEY,                  -- lo pone la base de datos
    input_id          INT REFERENCES input(id),            -- que tarea era
    worker_identifier VARCHAR(50) NOT NULL,                -- que worker la hizo
    result            TEXT NOT NULL,                       -- el texto ya procesado
    date              TIMESTAMP DEFAULT CURRENT_TIMESTAMP  -- cuando se guardo
);

-- Una tarea solo puede tener un resultado (si alguien la guarda dos veces, da error)
ALTER TABLE result ADD CONSTRAINT result_input_unico UNIQUE (input_id);

-- Las 100 tareas: generate_series da los numeros del 1 al 100
-- y por cada uno se mete una fila con el texto "tarea numero N - ..."
INSERT INTO input (description)
SELECT 'tarea numero ' || i || ' - texto de prueba para procesar'
FROM generate_series(1, 100) AS i;

-- Mostrar cuantas quedaron (deberian ser 100 en pending)
SELECT status, COUNT(*) FROM input GROUP BY status;
