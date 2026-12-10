// ============================================================
// Laboratorio 3 - Sistemas Operativos - Concurrencia con contenedores
// Integrantes: Jhon Alejandro Garcia Pareja y David Felipe Tovar Zurita
//
// Este programa es el "worker". Se ejecuta dentro de cada contenedor.
// Cada contenedor crea varios hilos (pthreads) y cada hilo:
//   1. Toma una tarea pendiente de la tabla input (sin chocar con otros)
//   2. La procesa
//   3. Guarda el resultado en la tabla result (BD compartida)
//   4. Escribe una linea en un archivo compartido entre contenedores
//
// Mecanismos de sincronizacion que usamos (vistos en clase):
//   - pthread_mutex  -> proteger el contador de tareas y la pantalla
//   - sem_t          -> limitar cuantos hilos usan la BD a la vez
//   - flock          -> proteger el archivo compartido entre contenedores
//   - FOR UPDATE SKIP LOCKED + transacciones -> lock dentro de Postgres
//   - SERIAL         -> el id autoincremental lo da la BD
// ============================================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <ctime>
#include <string>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/time.h>
#include <libpq-fe.h>

using namespace std;

#define NUM_HILOS 3          // hilos por contenedor
#define MAX_HILOS_EN_BD 2    // cuantos hilos pueden estar en la BD al tiempo

#define ARCHIVO_LOG      "/compartido/resultados.log"
#define ARCHIVO_CONTADOR "/compartido/contador.txt"

// ------------------- variables compartidas entre hilos -------------------
string nombre_worker;                 // nombre del contenedor (worker1, worker2...)
bool usar_lock_archivo = true;        // si es false se quita el flock (para ver el error)

int tareas_procesadas = 0;            // contador compartido -> region critica
pthread_mutex_t mutex_contador = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_t mutex_pantalla = PTHREAD_MUTEX_INITIALIZER;

sem_t sem_bd;                         // semaforo contador para la BD


// Devuelve la hora actual con milisegundos, ej: 14:03:22.517
string hora_actual() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    struct tm t;
    localtime_r(&tv.tv_sec, &t);
    char buf[32];
    sprintf(buf, "%02d:%02d:%02d.%03d", t.tm_hour, t.tm_min, t.tm_sec, (int)(tv.tv_usec / 1000));
    return string(buf);
}

// Imprime un mensaje. Usamos un mutex para que dos hilos no mezclen sus lineas.
void imprimir(string quien, string mensaje) {
    pthread_mutex_lock(&mutex_pantalla);
    printf("[%s] [%s] %s\n", hora_actual().c_str(), quien.c_str(), mensaje.c_str());
    fflush(stdout);
    pthread_mutex_unlock(&mutex_pantalla);
}

// Ejecuta una sentencia SQL sin resultado (BEGIN, COMMIT, etc).
// Devuelve true si salio bien.
bool ejecutar(PGconn *con, const char *sql) {
    PGresult *res = PQexec(con, sql);
    bool ok = (PQresultStatus(res) == PGRES_COMMAND_OK);
    if (!ok) {
        printf("Error en '%s': %s\n", sql, PQerrorMessage(con));
    }
    PQclear(res);
    return ok;
}

// Se conecta a Postgres. Los datos (host, usuario, clave, bd) los lee
// libpq solita de las variables de entorno PGHOST, PGUSER, etc.
// Si la BD no esta lista todavia, reintenta.
PGconn *conectar(string quien) {
    for (int intento = 1; intento <= 20; intento++) {
        PGconn *con = PQconnectdb("");
        if (PQstatus(con) == CONNECTION_OK) {
            return con;
        }
        imprimir(quien, "no se pudo conectar, reintentando...");
        PQfinish(con);
        sleep(1);
    }
    imprimir(quien, "no fue posible conectarse a la BD");
    exit(1);
}

// "Procesamiento" de la tarea: pasamos el texto a mayusculas y contamos vocales.
// Es algo sencillo, lo importante del laboratorio es la concurrencia.
string procesar(string texto) {
    int vocales = 0;
    for (int i = 0; i < (int)texto.size(); i++) {
        char c = toupper(texto[i]);
        texto[i] = c;
        if (c == 'A' || c == 'E' || c == 'I' || c == 'O' || c == 'U') vocales++;
    }
    return texto + " | vocales=" + to_string(vocales);
}

// Escribe en los archivos compartidos por TODOS los contenedores.
// Como son procesos distintos (en contenedores distintos) un mutex no sirve,
// por eso usamos flock() que es un lock del sistema operativo sobre el archivo.
void escribir_compartido(string quien, int id_input, int id_result) {
    // ---- 1. Contador global en archivo: leer, sumar 1 y escribir ----
    // Esto es exactamente el "counter = counter + 1" de clase pero entre contenedores.
    int fd = open(ARCHIVO_CONTADOR, O_RDWR | O_CREAT, 0666);
    if (usar_lock_archivo) flock(fd, LOCK_EX);          // acquire

    char buf[32] = {0};
    pread(fd, buf, sizeof(buf) - 1, 0);                  // leer valor actual
    int valor = atoi(buf);
    usleep(2000);                                        // (hace mas visible la carrera si no hay lock)
    valor = valor + 1;
    sprintf(buf, "%d\n", valor);
    ftruncate(fd, 0);
    pwrite(fd, buf, strlen(buf), 0);                     // escribir valor nuevo

    if (usar_lock_archivo) flock(fd, LOCK_UN);          // release
    close(fd);

    // ---- 2. Log compartido: una linea por tarea ----
    string linea = hora_actual() + " | " + quien + " | input=" + to_string(id_input)
                 + " | result_id=" + to_string(id_result)
                 + " | contador_global=" + to_string(valor) + "\n";

    int fd2 = open(ARCHIVO_LOG, O_WRONLY | O_CREAT | O_APPEND, 0666);
    flock(fd2, LOCK_EX);
    write(fd2, linea.c_str(), linea.size());             // una sola escritura corta
    flock(fd2, LOCK_UN);
    close(fd2);
}

// ======================== funcion de cada hilo ========================
void *trabajar(void *arg) {
    long num_hilo = (long)arg;
    string quien = nombre_worker + "-h" + to_string(num_hilo);
    unsigned int semilla = time(NULL) + num_hilo * 100 + getpid();

    PGconn *con = conectar(quien);
    imprimir(quien, "conectado a la base de datos");

    while (true) {
        // ---------- PASO 1: tomar una tarea pendiente ----------
        sem_wait(&sem_bd);     // como maximo MAX_HILOS_EN_BD hilos aqui adentro

        ejecutar(con, "BEGIN");
        // FOR UPDATE bloquea la fila que tomamos.
        // SKIP LOCKED hace que si otro worker ya la bloqueo, la saltemos y tomemos la siguiente.
        // Asi ningun par de workers toma la misma tarea.
        PGresult *res = PQexec(con,
            "SELECT id, description FROM input "
            "WHERE status = 'pending' "
            "ORDER BY id LIMIT 1 "
            "FOR UPDATE SKIP LOCKED");

        if (PQresultStatus(res) != PGRES_TUPLES_OK) {
            imprimir(quien, string("error en SELECT: ") + PQerrorMessage(con));
            PQclear(res);
            ejecutar(con, "ROLLBACK");
            sem_post(&sem_bd);
            break;
        }

        if (PQntuples(res) == 0) {        // ya no hay tareas pendientes
            PQclear(res);
            ejecutar(con, "COMMIT");
            sem_post(&sem_bd);
            imprimir(quien, "no hay mas tareas pendientes, termino");
            break;
        }

        string id_input = PQgetvalue(res, 0, 0);
        string descripcion = PQgetvalue(res, 0, 1);
        PQclear(res);

        // Marcamos la tarea como in_process (todavia tenemos el lock de la fila)
        const char *p1[1] = { id_input.c_str() };
        res = PQexecParams(con, "UPDATE input SET status = 'in_process' WHERE id = $1",
                           1, NULL, p1, NULL, NULL, 0);
        PQclear(res);
        ejecutar(con, "COMMIT");          // aqui se libera el lock de la fila

        sem_post(&sem_bd);

        imprimir(quien, "tomo la tarea input_id=" + id_input);

        // ---------- PASO 2: procesar (fuera de la BD) ----------
        string resultado = procesar(descripcion);
        usleep(100000 + rand_r(&semilla) % 400000);   // simula trabajo: 0.1 a 0.5 s

        // ---------- PASO 3: guardar el resultado ----------
        sem_wait(&sem_bd);

        ejecutar(con, "BEGIN");
        // OJO: NO calculamos el id nosotros (nada de MAX(id)+1).
        // Lo deja la BD con SERIAL y con RETURNING sabemos cual nos toco.
        const char *p2[3] = { id_input.c_str(), quien.c_str(), resultado.c_str() };
        res = PQexecParams(con,
            "INSERT INTO result (input_id, worker_identifier, result) "
            "VALUES ($1, $2, $3) RETURNING id",
            3, NULL, p2, NULL, NULL, 0);

        if (PQresultStatus(res) != PGRES_TUPLES_OK) {
            imprimir(quien, string("error en INSERT: ") + PQerrorMessage(con));
            PQclear(res);
            ejecutar(con, "ROLLBACK");    // si algo falla no queda nada a medias
            sem_post(&sem_bd);
            continue;
        }
        int id_result = atoi(PQgetvalue(res, 0, 0));
        PQclear(res);

        res = PQexecParams(con, "UPDATE input SET status = 'processed' WHERE id = $1",
                           1, NULL, p1, NULL, NULL, 0);
        PQclear(res);
        ejecutar(con, "COMMIT");          // el INSERT y el UPDATE quedan juntos (atomico)

        sem_post(&sem_bd);

        imprimir(quien, "guardo resultado id=" + to_string(id_result) + " (input " + id_input + ")");

        // ---------- PASO 4: archivo compartido ----------
        escribir_compartido(quien, atoi(id_input.c_str()), id_result);

        // ---------- contador local del contenedor (mutex) ----------
        pthread_mutex_lock(&mutex_contador);
        tareas_procesadas = tareas_procesadas + 1;     // region critica
        pthread_mutex_unlock(&mutex_contador);
    }

    PQfinish(con);
    return NULL;
}

// ================================ main ================================
int main() {
    // El nombre lo pasamos desde el docker-compose
    char *nombre = getenv("WORKER_NAME");
    if (nombre != NULL) {
        nombre_worker = nombre;
    } else {
        char host[64];
        gethostname(host, sizeof(host));
        nombre_worker = host;
    }

    char *lock = getenv("USAR_LOCK");
    if (lock != NULL && strcmp(lock, "0") == 0) {
        usar_lock_archivo = false;
    }

    imprimir(nombre_worker, "iniciando con " + to_string(NUM_HILOS) + " hilos"
             + (usar_lock_archivo ? " (flock activado)" : " (SIN flock!)"));

    sem_init(&sem_bd, 0, MAX_HILOS_EN_BD);

    pthread_t hilos[NUM_HILOS];
    for (long i = 0; i < NUM_HILOS; i++) {
        pthread_create(&hilos[i], NULL, trabajar, (void *)i);
    }
    for (int i = 0; i < NUM_HILOS; i++) {
        pthread_join(hilos[i], NULL);
    }

    imprimir(nombre_worker, "FIN. Tareas procesadas por este contenedor: " + to_string(tareas_procesadas));
    return 0;
}
