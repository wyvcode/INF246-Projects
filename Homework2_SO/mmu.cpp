// La cola de frames se ha implementado como una lista, ya que, a pesar que sea menos conveniente, 
// el enunciado especifibaba que esta fuese una lista
#include <fstream>
#include <iostream>
#include <list>
#include <string>
#include <vector>

struct Page {
    bool V = 0;
    bool U = 0;
    bool D = 0;
    int frame = 0;
};

/**
 * Intenta acceder a una página virtual mediante write o read, si no está cargada
 * se actualiza el bit V y agrega la página virtual a la lista fifo,
 * y si no hay espacio en la cola de frames, se actualiza
 * buscando y eliminando una víctima en fifoPages.
 * 
 * @param table Tabla de páginas virtuales
 * @param freeFrames Lista de frames libres (no utilizados) a escoger
 * @param fifoPages lista de páginas utilizadas en orden FIFO 
 * @param pageNumber número de página virtual a la que se quiere acceder
 * @param write Si la instrucción es write (W) o no (Read)
 * @return void
 */
void accederPag(std::vector<Page>& table, std::list<int>& freeFrames,
                std::list<int>& fifoPages, int pageNumber, bool write) {
    Page& page = table[pageNumber - 1];

    if (!page.V) {
        int frame;
        if (!freeFrames.empty()) {
            frame = freeFrames.front();
            freeFrames.pop_front();
        } else {
            int victimNum = fifoPages.front();
            fifoPages.pop_front();
            Page& victim = table[victimNum - 1];
            victim.V = false;
            frame = victim.frame;
        }

        page = {1, 0, 0, frame};
        fifoPages.push_back(pageNumber);
    }

    page.U = 1;
    if (write) page.D = 1;
}

/**
 * Libera una página cuyo V = 0, actualizando V a 0 y
 * eliminándolo de fifoPages, y haciendo que su frame esté disponible
 * @param table Tabla de páginas virtuales
 * @param freeFrames Lista de frames libres (no utilizados) a escoger
 * @param fifoPages lista de páginas utilizadas en orden FIFO 
 * @param pageNumber número de página virtual a la que se quiere liberar
 * @return void
 */
void liberarPag(std::vector<Page>& table, std::list<int>& freeFrames,
              std::list<int>& fifoPages, int pageNumber) {
    Page& page = table[pageNumber - 1];
    if (!page.V) return;

    page.V = 0;
    freeFrames.push_back(page.frame);
    fifoPages.remove(pageNumber);
}

int main(int argc, char* argv[]) {
    if (argc != 4) {
        std::cerr << "Uso: mmu <paginas> <frames> <archivo de secuencias>\n";
        return 1;
    }

    int PAGES =  std::stoi(argv[1]);
    int FRAMES = std::stoi(argv[2]);

    std::ifstream instructionsf(argv[3]);
    if (!instructionsf.is_open()) {
        std::cerr << "Error: no se pudo abrir el archivo \"" << argv[3] << "\".\n";
        return 1;
    }

    std::vector<Page> table(PAGES);
    std::list<int> freeFrames;
    std::list<int> fifoPages;
    for (int frame = 1; frame <= FRAMES; ++frame)
        freeFrames.push_back(frame);

    std::string ins;
    while (instructionsf >> ins) {
        if (ins.size() < 2) {
            std::cerr << "Error: instrucción inválida: \"" << ins << "\".\n";
            return 1;
        }
        // Operación
        char op = ins[0];
        // Convertir a mayúscula si es minúscula
        if ('a' <= op && op <= 'z') op -= 'a' - 'A';

        if (op != 'R' && op != 'W' && op != 'F') {
            std::cerr << "Error: comando incorrecto: \"" << ins[0] << "\".\n";
            return 1;
        }
        // Se escoge el número de página con (de ins, índice 1 en adelante)
        int pageNumber = std::stoi(ins.substr(1));

        if (op == 'R' || op == 'W') {
            accederPag(table, freeFrames, fifoPages, pageNumber, op == 'W');
        } else {
            liberarPag(table, freeFrames, fifoPages, pageNumber);
        }
    }
    instructionsf.close();
    // Imprimir la tabla
    std::cout << "Página\tV\tU\tD\tFrame\n";
    for (int i = 0; i < PAGES; ++i) {
        const Page& page = table[i];
        std::cout << i + 1 << '\t' << page.V << '\t' << page.U << '\t'
                  << page.D << '\t' << page.frame << '\n';
    }

    return 0;
}
