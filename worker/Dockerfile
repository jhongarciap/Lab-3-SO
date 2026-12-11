# Como se arma el contenedor del worker
FROM debian:bookworm-slim

# instalar el compilador de C++ y la libreria para hablar con Postgres
RUN apt-get update && apt-get install -y g++ libpq-dev && rm -rf /var/lib/apt/lists/*

WORKDIR /app
COPY worker.cpp .

# compilar el programa
RUN g++ -o worker worker.cpp -I/usr/include/postgresql -lpq -lpthread

# lo que corre cuando arranca el contenedor
CMD ["./worker"]
