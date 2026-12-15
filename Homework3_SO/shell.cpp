#include <iostream>
#include <string>
#include <vector>
#include <sstream>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <csignal>
#include <unistd.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <limits.h>
#include <cctype>

using namespace std;

struct Comando {
    vector<string> args;
    string entrada;
    string salida;
    bool agregar = false;
};

struct Tarea {
    vector<Comando> comandos;
    bool segundoPlano = false;
};

vector<string> historial;
int estado = 0;

// Convierte una linea escrita por el usuario en palabras y simbolos especiales.
// Tambien procesa comillas, variables de entorno, comentarios y el caracter ~.
bool dividir(const string &linea, vector<string> &palabras) {
    string palabra;

    for (size_t i = 0; i < linea.size(); i++) {
        char c = linea[i];

        if (isspace((unsigned char)c)) {
            if (!palabra.empty()) {
                palabras.push_back(palabra);
                palabra.clear();
            }
        } else if (c == '\'' || c == '"') {
            char comilla = c;
            i++;
            while (i < linea.size() && linea[i] != comilla) {
                if (comilla == '"' && linea[i] == '\\' && i + 1 < linea.size()) {
                    i++;
                    palabra += linea[i];
                } else if (comilla == '"' && linea[i] == '$') {
                    size_t j = i + 1;
                    while (j < linea.size() && (isalnum((unsigned char)linea[j]) || linea[j] == '_'))
                        j++;
                    string nombre = linea.substr(i + 1, j - i - 1);
                    const char *valor = getenv(nombre.c_str());
                    if (valor) palabra += valor;
                    i = j;
                    continue;
                } else {
                    palabra += linea[i];
                }
                i++;
            }
            if (i == linea.size()) {
                cerr << "mysh: comilla sin cerrar\n";
                return false;
            }
        } else if (c == '\\' && i + 1 < linea.size()) {
            palabra += linea[i + 1];
            i++;
        } else if (c == '$') {
            size_t j = i + 1;
            while (j < linea.size() && (isalnum((unsigned char)linea[j]) || linea[j] == '_'))
                j++;
            string nombre = linea.substr(i + 1, j - i - 1);
            if (!nombre.empty()) {
                const char *valor = getenv(nombre.c_str());
                if (valor) palabra += valor;
            } else {
                palabra += '$';
            }
            i = j - 1;
        } else if (c == '#' && palabra.empty()) {
            break;
        } else if (c == '|') {
            if (!palabra.empty()) {
                palabras.push_back(palabra);
                palabra.clear();
            }
            palabras.push_back("|");
        } else if (c == ';' || c == '&') {
            if (!palabra.empty()) {
                palabras.push_back(palabra);
                palabra.clear();
            }
            palabras.push_back(string(1, c));
        } else if (c == '<') {
            if (!palabra.empty()) {
                palabras.push_back(palabra);
                palabra.clear();
            }
            palabras.push_back("<");
        } else if (c == '>') {
            if (!palabra.empty()) {
                palabras.push_back(palabra);
                palabra.clear();
            }
            if (i + 1 < linea.size() && linea[i + 1] == '>') {
                palabras.push_back(">>");
                i++;
            } else {
                palabras.push_back(">");
            }
        } else if (c == '~' && palabra.empty()) {
            const char *home = getenv("HOME");
            palabra += home ? home : "~";
        } else {
            palabra += c;
        }
    }

    if (!palabra.empty()) palabras.push_back(palabra);
    return true;
}

// Organiza las palabras en comandos y tareas separadas por tuberias o punto y coma.
// Guarda tambien las redirecciones de entrada y salida.
bool analizar(const vector<string> &palabras, vector<Tarea> &tareas) {
    Tarea tarea;
    Comando comando;

    for (size_t i = 0; i < palabras.size(); i++) {
        string p = palabras[i];

        if (p == "|") {
            if (comando.args.empty()) {
                cerr << "shell: error cerca de '|'\n";
                return false;
            }
            tarea.comandos.push_back(comando);
            comando = Comando();
        } else if (p == ";" || p == "&") {
            if (comando.args.empty() && tarea.comandos.empty()) {
                cerr << "shell: error cerca de '" << p << "'\n";
                return false;
            }
            if (!comando.args.empty()) {
                tarea.comandos.push_back(comando);
                comando = Comando();
            }
            tarea.segundoPlano = (p == "&");
            tareas.push_back(tarea);
            tarea = Tarea();
        } else if (p == "<" || p == ">" || p == ">>") {
            if (i + 1 >= palabras.size()) {
                cerr << "shell: falta nombre de archivo\n";
                return false;
            }
            if (p == "<") comando.entrada = palabras[++i];
            else {
                comando.salida = palabras[++i];
                comando.agregar = (p == ">>");
            }
        } else {
            comando.args.push_back(p);
        }
    }

    if (!comando.args.empty()) tarea.comandos.push_back(comando);
    if (!tarea.comandos.empty()) tareas.push_back(tarea);
    return true;
}

// Indica si el nombre corresponde a un comando que debe ejecutarse dentro del shell.
bool interno(const string &nombre) {
    return nombre == "cd" || nombre == "pwd" || nombre == "exit" ||
           nombre == "export" || nombre == "unset" || nombre == "history" ||
           nombre == "help";
}

// Ejecuta los comandos incorporados: cd, pwd, exit, export, unset, history y help.
// Devuelve el estado de finalizacion que despues puede usar el shell.
int ejecutarInterno(const vector<string> &args) {
    string nombre = args[0];

    if (nombre == "cd") {
        const char *dir = args.size() > 1 ? args[1].c_str() : getenv("HOME");
        if (args.size() > 1 && args[1] == "-")
            dir = getenv("OLDPWD");
        if (!dir) {
            cerr << "cd: no hay directorio\n";
            return 1;
        }
        char anterior[PATH_MAX];
        if (getcwd(anterior, sizeof anterior))
            setenv("OLDPWD", anterior, 1);
        if (chdir(dir) != 0) {
            cerr << "cd: " << dir << ": " << strerror(errno) << "\n";
            return 1;
        }
        char actual[PATH_MAX];
        if (getcwd(actual, sizeof actual))
            setenv("PWD", actual, 1);
        return 0;
    }
    if (nombre == "pwd") {
        char dir[PATH_MAX];
        if (getcwd(dir, sizeof dir)) {
            cout << dir << "\n";
            return 0;
        }
        return 1;
    }
    if (nombre == "exit") {
        exit(args.size() > 1 ? atoi(args[1].c_str()) : 0);
    }
    if (nombre == "export") {
        for (size_t i = 1; i < args.size(); i++) {
            size_t igual = args[i].find('=');
            if (igual != string::npos)
                setenv(args[i].substr(0, igual).c_str(),
                       args[i].substr(igual + 1).c_str(), 1);
        }
        return 0;
    }
    if (nombre == "unset") {
        for (size_t i = 1; i < args.size(); i++)
            unsetenv(args[i].c_str());
        return 0;
    }
    if (nombre == "history") {
        for (size_t i = 0; i < historial.size(); i++)
            cout << i + 1 << " " << historial[i] << "\n";
        return 0;
    }
    if (nombre == "help") {
        cout << "Comandos: cd, pwd, exit, export, unset, history, help\n";
        cout << "Soporta: | < > >> & ; comillas, $VAR y ~\n";
        return 0;
    }
    return 1;
}

// Cambia la entrada o salida de un proceso segun las redirecciones del comando.
// La opcion agregar permite escribir al final del archivo en vez de reemplazarlo.
void aplicarRedireccion(const Comando &comando) {
    if (!comando.entrada.empty()) {
        int fd = open(comando.entrada.c_str(), O_RDONLY);
        if (fd < 0) {
            cerr << "shell: " << comando.entrada << ": " << strerror(errno) << "\n";
            _exit(1);
        }
        dup2(fd, STDIN_FILENO);
        close(fd);
    }
    if (!comando.salida.empty()) {
        int modo = O_WRONLY | O_CREAT;
        modo |= comando.agregar ? O_APPEND : O_TRUNC;
        int fd = open(comando.salida.c_str(), modo, 0644);
        if (fd < 0) {
            cerr << "shell: " << comando.salida << ": " << strerror(errno) << "\n";
            _exit(1);
        }
        dup2(fd, STDOUT_FILENO);
        close(fd);
    }
}

// Reemplaza el proceso hijo por un programa externo usando execv.
// Si el programa no existe o no puede ejecutarse, muestra un error y termina el proceso.
void ejecutarExterno(const Comando &comando) {
    vector<char*> argv;
    for (const string &arg : comando.args)
        argv.push_back(const_cast<char*>(arg.c_str()));
    argv.push_back(nullptr); // Necesario para execv

    string nombre = comando.args[0];
    if (nombre.find('/') != string::npos) {
        execv(nombre.c_str(), argv.data());
    } else {
        const char *path = getenv("PATH");
        string directorios = path ? path : "/bin:/usr/bin";
        vector<char> copiaPath(directorios.begin(), directorios.end());
        copiaPath.push_back('\0');

        char *directorio = strtok(copiaPath.data(), ":");
        while (directorio != nullptr) {
            string programa = string(directorio) + "/" + nombre;
            execv(programa.c_str(), argv.data());
            directorio = strtok(nullptr, ":");
        }
    }

    cerr << "shell: " << nombre << ": "
         << (errno == ENOENT ? "comando no encontrado" : strerror(errno)) << "\n";
    _exit(errno == ENOENT ? 127 : 126);
}

// Crea procesos para ejecutar una tarea y conecta sus tuberias.
// Espera los procesos normales y permite continuar sin esperar si la tarea esta en segundo plano.
void ejecutarTarea(const Tarea &tarea) {
    int cantidad = tarea.comandos.size();

    if (cantidad == 1) {
        Comando comando = tarea.comandos[0];
        if (interno(comando.args[0]) && comando.entrada.empty() && comando.salida.empty()) {
            estado = ejecutarInterno(comando.args);
            return;
        }
    }

    vector<pid_t> hijos;
    int anterior = -1;

    for (int i = 0; i < cantidad; i++) {
        int tuberia[2] = {-1, -1};
        if (i + 1 < cantidad) {
            if (pipe(tuberia) < 0) {
                perror("pipe");
                break;
            }
        }

        pid_t pid = fork();
        
        if (pid < 0) {
            perror("fork");
            break;
        }
        // proceso hijo
        if (pid == 0) {
            signal(SIGINT, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);

            if (anterior != -1) {
                dup2(anterior, STDIN_FILENO);
                close(anterior);
            }
            if (tuberia[1] != -1) {
                dup2(tuberia[1], STDOUT_FILENO);
                close(tuberia[0]);
                close(tuberia[1]);
            }

            aplicarRedireccion(tarea.comandos[i]);
            if (interno(tarea.comandos[i].args[0])) {
                int resultado = ejecutarInterno(tarea.comandos[i].args);
                cout.flush();
                _exit(resultado);
            }
            ejecutarExterno(tarea.comandos[i]);
        }

        hijos.push_back(pid);
        if (anterior != -1) close(anterior);
        if (tuberia[1] != -1) close(tuberia[1]);
        anterior = tuberia[0];
    }
    if (anterior != -1) close(anterior);

    if (tarea.segundoPlano) {
        if (!hijos.empty())
            cout << "[bg] pid " << hijos.back() << "\n";
        return;
    }

    for (size_t i = 0; i < hijos.size(); i++) {
        int status;
        waitpid(hijos[i], &status, 0);
        if (i + 1 == hijos.size()) {
            if (WIFEXITED(status))
                estado = WEXITSTATUS(status);
            else if (WIFSIGNALED(status))
                estado = 128 + WTERMSIG(status);
        }
    }
}

// Genera el texto que se muestra antes de cada comando.
// Cambia la ruta del directorio personal por ~ para que el prompt sea mas corto.
string prompt() {
    char dir[PATH_MAX] = "?";
    getcwd(dir, sizeof dir);
    string texto = dir;
    const char *home = getenv("HOME");
    if (home) {
        string rutaCasa = home;
        if (texto.compare(0, rutaCasa.size(), rutaCasa) == 0)
            texto = "~" + texto.substr(rutaCasa.size());
    }
    return texto + "$ ";
}

// Inicia el shell, lee comandos y ejecuta uno por uno hasta recibir exit o fin de entrada.
int main() {
    signal(SIGINT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);

    while (true) {
        int status;
        while (waitpid(-1, &status, WNOHANG) > 0) {}

        if (isatty(STDIN_FILENO))
            cout << prompt() << flush;

        string linea;
        if (!getline(cin, linea)) {
            if (cin.eof()) break;
            cin.clear();
            continue;
        }
        if (linea.find_first_not_of(" \t") == string::npos)
            continue;

        historial.push_back(linea);

        vector<string> palabras;
        if (!dividir(linea, palabras) || palabras.empty())
            continue;

        vector<Tarea> tareas;
        if (!analizar(palabras, tareas))
            continue;

        for (const Tarea &tarea : tareas)
            ejecutarTarea(tarea);
    }
    return estado;
}
