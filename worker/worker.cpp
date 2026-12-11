// Laboratorio 3 - Sistemas Operativos
// Jhon Alejandro Garcia Pareja y David Felipe Tovar Zurita
//
// Cada contenedor corre este programa con 3 hilos.
// Cada hilo: toma una tarea -> la procesa -> guarda el resultado -> escribe en el archivo compartido

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cctype>
#include <string>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <libpq-fe.h>
using namespace std;

string worker;          // nombre del contenedor: worker1, worker2...
bool usar_flock = true; // con USAR_LOCK=0 se apaga para ver la condicion de carrera

int procesadas = 0;                                  // contador compartido por los hilos
pthread_mutex_t mutex_contador = PTHREAD_MUTEX_INITIALIZER;
sem_t semaforo_bd;                                   // maximo 2 hilos en la base de datos a la vez


// PATRON SINGLETON: solo existe UNA bitacora por contenedor.
// Asi todos los hilos usan el mismo mutex para imprimir y no se mezclan los mensajes.
class Bitacora {
public:
    static Bitacora& instancia() {
        static Bitacora unica;   // se crea una sola vez
        return unica;
    }
    void imprimir(string texto) {
        pthread_mutex_lock(&mutex);
        printf("%s\n", texto.c_str());
        fflush(stdout);
        pthread_mutex_unlock(&mutex);
    }
private:
    Bitacora() {}   // constructor privado: nadie mas puede crear otra
    pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
};


// Suma 1 al contador del archivo compartido entre TODOS los contenedores.
// Un mutex no sirve entre contenedores (son procesos distintos), por eso usamos flock.
void escribir_archivo(string hilo, string tarea) {
    int fd = open("/compartido/contador.txt", O_RDWR | O_CREAT, 0666);
    if (usar_flock) flock(fd, LOCK_EX);   // tomar el lock

    char buf[16] = {0};
    pread(fd, buf, 15, 0);                // leer
    int valor = atoi(buf) + 1;            // sumar
    usleep(2000);                         // pausa para que se note el error sin lock
    sprintf(buf, "%d\n", valor);
    pwrite(fd, buf, strlen(buf), 0);      // escribir

    if (usar_flock) flock(fd, LOCK_UN);   // soltar el lock
    close(fd);

    // log compartido: una linea corta escrita de una sola vez
    string linea = hilo + " | tarea " + tarea + " | contador=" + to_string(valor) + "\n";
    int log = open("/compartido/resultados.log", O_WRONLY | O_CREAT | O_APPEND, 0666);
    flock(log, LOCK_EX);
    write(log, linea.c_str(), linea.size());
    flock(log, LOCK_UN);
    close(log);
}


void *hilo(void *arg) {
    string yo = worker + "-h" + to_string((long)arg);
    PGconn *bd = PQconnectdb("");   // cada hilo con su propia conexion
    Bitacora &bitacora = Bitacora::instancia();

    while (true) {
        // 1. TOMAR UNA TAREA. SKIP LOCKED: si otro ya la tomo, salta a la siguiente.
        sem_wait(&semaforo_bd);
        PQexec(bd, "BEGIN");
        PGresult *r = PQexec(bd, "SELECT id, description FROM input WHERE status = 'pending' "
                                 "ORDER BY id LIMIT 1 FOR UPDATE SKIP LOCKED");
        if (PQntuples(r) == 0) {            // ya no hay tareas
            PQexec(bd, "COMMIT");
            sem_post(&semaforo_bd);
            break;
        }
        string id = PQgetvalue(r, 0, 0);
        string texto = PQgetvalue(r, 0, 1);
        PQexec(bd, ("UPDATE input SET status = 'in_process' WHERE id = " + id).c_str());
        PQexec(bd, "COMMIT");
        sem_post(&semaforo_bd);
        bitacora.imprimir(yo + " tomo la tarea " + id);

        // 2. PROCESAR: pasar el texto a mayusculas (y esperar un poco para simular trabajo)
        for (char &c : texto) c = toupper(c);
        usleep(100000 + rand() % 400000);

        // 3. GUARDAR. No mandamos el id: lo pone la base de datos (SERIAL).
        sem_wait(&semaforo_bd);
        PQexec(bd, "BEGIN");
        PQexec(bd, ("INSERT INTO result (input_id, worker_identifier, result) VALUES ("
                    + id + ", '" + yo + "', '" + texto + "')").c_str());
        PQexec(bd, ("UPDATE input SET status = 'processed' WHERE id = " + id).c_str());
        PQexec(bd, "COMMIT");               // el INSERT y el UPDATE quedan juntos
        sem_post(&semaforo_bd);
        bitacora.imprimir(yo + " guardo la tarea " + id);

        // 4. ARCHIVO COMPARTIDO
        escribir_archivo(yo, id);

        pthread_mutex_lock(&mutex_contador);
        procesadas++;                       // seccion critica entre los hilos
        pthread_mutex_unlock(&mutex_contador);
    }
    PQfinish(bd);
    return NULL;
}


int main() {
    worker = getenv("WORKER_NAME");
    usar_flock = string(getenv("USAR_LOCK")) != "0";
    srand(getpid());
    sem_init(&semaforo_bd, 0, 2);

    pthread_t hilos[3];
    for (long i = 0; i < 3; i++) pthread_create(&hilos[i], NULL, hilo, (void *)i);
    for (int i = 0; i < 3; i++) pthread_join(hilos[i], NULL);

    Bitacora::instancia().imprimir(worker + " termino. Tareas procesadas: " + to_string(procesadas));
    return 0;
}
