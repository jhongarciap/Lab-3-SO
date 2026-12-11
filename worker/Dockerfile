# Imagen del worker: compilamos el programa en C++ con libpq (cliente de Postgres)
FROM debian:bookworm-slim

RUN apt-get update && apt-get install -y g++ libpq-dev && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY worker.cpp .

# -I = carpeta donde Debian deja libpq-fe.h, -lpq = libreria de Postgres, -lpthread = hilos
RUN g++ -o worker worker.cpp -I/usr/include/postgresql -lpq -lpthread

CMD ["./worker"]
