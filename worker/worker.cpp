// Laboratorio 3 - Sistemas Operativos
// Jhon Alejandro Garcia Pareja y David Felipe Tovar Zurita
//
// Este programa corre dentro de cada uno de los 5 contenedores.
// Cada contenedor abre 3 hilos, y cada hilo repite lo mismo hasta que no queden tareas:
//   1. pide una tarea a la base de datos
//   2. la procesa (pasa el texto a mayusculas)
//   3. guarda el resultado en la base de datos
//   4. suma 1 a un contador que esta en un archivo que comparten todos los contenedores

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>
#include <pthread.h>    // hilos y mutex
#include <semaphore.h>  // semaforos
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>   // flock
#include <libpq-fe.h>   // para hablar con Postgres
using namespace std;

string worker;          // el nombre de este contenedor (worker1, worker2...)
bool usar_flock = true; // si se pone en false, el archivo queda sin lock (para ver el error)

int procesadas = 0;     // cuantas tareas lleva este contenedor (lo suman sus 3 hilos)
pthread_mutex_t mutex_contador = PTHREAD_MUTEX_INITIALIZER;  // lock para ese contador
sem_t semaforo_bd;      // deja entrar maximo 2 hilos a la base de datos al mismo tiempo


// Bitacora: la que imprime los mensajes en pantalla.
// Es un Singleton: solo hay una para todo el contenedor y todos los hilos usan esa misma.
// Si cada hilo tuviera la suya, cada uno tendria su propio lock y los mensajes se mezclarian.
class Bitacora {
public:
    // siempre devuelve la misma bitacora (la crea la primera vez que se pide)
    static Bitacora& instancia() {
        static Bitacora unica;
        return unica;
    }
    // imprime un mensaje; con el lock, solo un hilo imprime a la vez
    void imprimir(string texto) {
        pthread_mutex_lock(&mutex);
        printf("%s\n", texto.c_str());
        fflush(stdout);
        pthread_mutex_unlock(&mutex);
    }
private:
    Bitacora() {}   // es privado para que nadie pueda crear otra bitacora
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
};


// Suma 1 al contador que esta en /compartido/contador.txt.
// Ese archivo lo usan los 5 contenedores. Si dos leen el mismo numero al tiempo,
// los dos escriben el mismo resultado y se pierde una suma.
// Para evitarlo se usa flock: mientras un contenedor tiene el archivo, los demas esperan.
// (Aqui no sirve un mutex, porque el mutex solo lo ven los hilos de un mismo contenedor.)
void escribir_archivo(string hilo, string tarea) {
    int archivo = open("/compartido/contador.txt", O_RDWR | O_CREAT, 0666);
    if (usar_flock) flock(archivo, LOCK_EX);   // pedir el archivo (si otro lo tiene, espera)

    char numero[16] = {0};
    pread(archivo, numero, 15, 0);             // leer el numero que hay
    int valor = atoi(numero) + 1;              // sumarle 1
    usleep(2000);                              // pausa corta para que el error se note sin lock
    sprintf(numero, "%d\n", valor);
    pwrite(archivo, numero, strlen(numero), 0);  // escribir el numero nuevo

    if (usar_flock) flock(archivo, LOCK_UN);   // soltar el archivo
    close(archivo);

    // Tambien se anota una linea en /compartido/resultados.log
    string linea = hilo + " | tarea " + tarea + " | contador=" + to_string(valor) + "\n";
    int log = open("/compartido/resultados.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    flock(log, LOCK_EX);
    write(log, linea.c_str(), linea.size());   // la linea se escribe completa de una vez
    flock(log, LOCK_UN);
    close(log);
}


// Lo que hace cada hilo
void *hilo(void *arg) {
    string yo = worker + "-h" + to_string((long)arg);   // ej: worker2-h1
    PGconn *bd = PQconnectdb("");   // cada hilo abre su propia conexion a la base de datos
    Bitacora &bitacora = Bitacora::instancia();

    while (true) {
        // ---- 1. PEDIR UNA TAREA ----
        // Se busca la primera tarea en 'pending'.
        // FOR UPDATE: la tarea queda apartada para este hilo.
        // SKIP LOCKED: si otro hilo ya aparto esa tarea, se salta y se toma la siguiente.
        // Asi dos hilos nunca agarran la misma tarea.
        sem_wait(&semaforo_bd);
        PQexec(bd, "BEGIN");
        PGresult *r = PQexec(bd, "SELECT id, description FROM input WHERE status = 'pending' "
                                 "ORDER BY id LIMIT 1 FOR UPDATE SKIP LOCKED");
        if (PQntuples(r) == 0) {   // no llego ninguna: ya no quedan tareas
            PQexec(bd, "COMMIT");
            sem_post(&semaforo_bd);
            break;
        }
        string id = PQgetvalue(r, 0, 0);
        string texto = PQgetvalue(r, 0, 1);
        PQexec(bd, ("UPDATE input SET status = 'in_process' WHERE id = " + id).c_str());
        PQexec(bd, "COMMIT");      // aqui se suelta la tarea apartada
        sem_post(&semaforo_bd);
        bitacora.imprimir(yo + " tomo la tarea " + id);

        // ---- 2. PROCESAR ----
        // Se pasa el texto a mayusculas y se espera un rato al azar (como si fuera trabajo pesado)
        for (char &c : texto) c = toupper(c);
        usleep(100000 + rand() % 400000);   // entre 0.1 y 0.5 segundos

        // ---- 3. GUARDAR EL RESULTADO ----
        // No se manda el id del resultado: la base de datos lo pone sola (1, 2, 3...).
        // Guardar el resultado y marcar la tarea como 'processed' van juntos entre
        // BEGIN y COMMIT: o se hacen los dos o no se hace ninguno.
        sem_wait(&semaforo_bd);
        PQexec(bd, "BEGIN");
        PQexec(bd, ("INSERT INTO result (input_id, worker_identifier, result) VALUES ("
                    + id + ", '" + yo + "', '" + texto + "')").c_str());
        PQexec(bd, ("UPDATE input SET status = 'processed' WHERE id = " + id).c_str());
        PQexec(bd, "COMMIT");
        sem_post(&semaforo_bd);
        bitacora.imprimir(yo + " guardo la tarea " + id);

        // ---- 4. ARCHIVO COMPARTIDO ----
        escribir_archivo(yo, id);

        // Sumar 1 a las tareas de este contenedor. Los 3 hilos usan esta variable,
        // asi que se pone el mutex para que no sumen al mismo tiempo.
        pthread_mutex_lock(&mutex_contador);
        procesadas++;
        pthread_mutex_unlock(&mutex_contador);
    }
    PQfinish(bd);   // cerrar la conexion
    return NULL;
}


int main() {
    // El nombre y si se usa lock vienen del docker-compose.yml
    worker = getenv("WORKER_NAME");
    usar_flock = string(getenv("USAR_LOCK")) != "0";
    srand(getpid());
    sem_init(&semaforo_bd, 0, 2);   // el semaforo empieza en 2: dos hilos pueden pasar a la vez

    // crear los 3 hilos y esperar a que terminen
    pthread_t hilos[3];
    for (long i = 0; i < 3; i++) pthread_create(&hilos[i], NULL, hilo, (void *)i);
    for (int i = 0; i < 3; i++) pthread_join(hilos[i], NULL);

    Bitacora::instancia().imprimir(worker + " termino. Tareas procesadas: " + to_string(procesadas));
    return 0;
}
