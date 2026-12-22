#include "check.hpp"
#include "categorize.hpp"
#include "classifier.hpp"
#include "sorter.hpp"
#include "fold.hpp"

using namespace fsolve;

static const Config& golden_cfg() {
    static const Config cfg = load_config(FSOLVE_SOURCE_DIR "/config/subjects.cfg");
    return cfg;
}

// Winning section code (decoys included), or "-" if nothing passes the thresholds.
static std::string winner(std::string_view name, std::string_view ext, std::string_view text) {
    static const Classifier clf(golden_cfg());
    const Decision d = clf.classify(fold(name), ext, fold(text));
    return d.subject < 0 ? "-" : golden_cfg().subjects[d.subject].code;
}

// Destination subject code, or "-" if the file stays in Downloads (no winner or a decoy won).
static std::string verdict(std::string_view name, std::string_view ext, std::string_view text) {
    const std::string w = winner(name, ext, text);
    for (const Subject& s : golden_cfg().subjects)
        if (s.code == w && s.keep) return "-";
    return w;
}

TEST(golden_daw_course_pdf) {
    CHECK_EQ(verdict("Curs_5", ".pdf",
                     "1\n\nDezvoltarea Aplicațiilor Web utilizând ASP.NET Core MVC\nCurs 5\n\nCuprins\n"
                     "Model (Stratul business – prelucrarea datelor) ....... 2\n"
                     "Entity Framework Core ....... 3\nInstalare Entity Framework Core ....... 4\n"),
             std::string("DAW"));
}

TEST(golden_pf_haskell_lab) {
    CHECK_EQ(verdict("lab11", ".pdf",
                     "Laboratorul 11: Functori\n\n-- class Functor f where\n"
                     "-- fmap :: ( a -> b ) -> f a -> f b\n"
                     "Scrieți instanțe ale clasei Functor pentru tipurile de date descrise mai jos.\n"
                     "newtype Identity a = Identity a\ndata Pair a = Pair a a\n"),
             std::string("PF"));
}

TEST(golden_so_model) {
    CHECK_EQ(verdict("model-so", ".pdf",
                     "Laborator Sisteme de operare — Model\n1. Se dă următorul program:\n"
                     "# include <unistd .h>\n\nint main(void)\n{\nint n = 5;\nwhile (n > 0)\n"
                     "n -= (fork () == 0 ? 2 : 1);\nreturn 0;\n}\n"),
             std::string("SO"));
}

TEST(golden_so_name_needs_support) {
    CHECK_EQ(verdict("so-lab-9", ".pdf", ""), std::string("-"));
    CHECK_EQ(verdict("so-lab-9", ".pdf", "Laborator 9: apeluri de sistem, fork si waitpid"), std::string("SO"));
}

TEST(golden_af_graph_homework) {
    CHECK_EQ(verdict("Tema_3", ".pdf",
                     "Tema laborator: implementați algoritmul lui Dijkstra pentru drum minim "
                     "într-un graf orientat cu costuri pe muchii. Comparați cu Bellman-Ford."),
             std::string("AF"));
}

TEST(golden_ps_random_variables) {
    CHECK_EQ(verdict("Seminar_4", ".pdf",
                     "Fie X o variabilă aleatoare cu distribuția binomială de parametri n și p. "
                     "Calculați speranța matematică și dispersia. În R: rbinom(10, 5, 0.3)"),
             std::string("PS"));
}

TEST(golden_sabd_plsql) {
    CHECK_EQ(verdict("Lab 7", ".pdf",
                     "Laborator 7 - Cursoare explicite\n"
                     "CREATE OR REPLACE PROCEDURE afiseaza IS\n CURSOR c IS SELECT * FROM emp;\n"
                     " v c%ROWTYPE;\nBEGIN\n OPEN c; FETCH c INTO v;\n DBMS_OUTPUT.PUT_LINE(v.nume);\n"
                     "EXCEPTION WHEN OTHERS THEN NULL;\nEND;"),
             std::string("SABD"));
}

TEST(golden_non_uni_presentation_stays) {
    CHECK_EQ(verdict("Prezentare Pre-Caravană-2", ".pdf",
                     "Prezentare Pre-Caravană. Oportunități de internship și voluntariat pentru studenți. "
                     "Înscrieri până pe 30 noiembrie."),
             std::string("-"));
}

TEST(golden_non_uni_invoice_stays) {
    CHECK_EQ(verdict("factura_noiembrie", ".pdf",
                     "Factură fiscală nr. 123. Total de plată: 250 lei. Servicii de internet și televiziune."),
             std::string("-"));
}

TEST(golden_photo_stays) {
    CHECK_EQ(verdict("WhatsApp Image 2026-11-21 at 04.22.00", ".jpeg", ""), std::string("-"));
}

TEST(golden_english_linux_devops_stays) {
    CHECK_EQ(verdict("linux-guide", ".pdf",
                     "A practical guide to Linux administration. The kernel schedules every thread and "
                     "exposes services through each syscall. Open a shell, run bash scripts and use a pipe "
                     "to connect processes. Avoid a deadlock by taking each mutex in a fixed order. "
                     "POSIX defines fork for creating new processes. Container runtimes rely on these."),
             std::string("-"));
}

TEST(golden_dotnet_job_ad_stays) {
    CHECK_EQ(verdict("anunt-angajare", ".pdf",
                     "Căutăm un dezvoltator .NET pentru echipa noastră din București. Cerințe: C#, "
                     "ASP.NET Core MVC, Entity Framework, LINQ, SQL Server, Visual Studio, "
                     "Dependency Injection. Oferim salariu competitiv și program flexibil."),
             std::string("-"));
}

TEST(golden_ins_statistics_report_stays) {
    CHECK_EQ(verdict("raport-ins", ".pdf",
                     "Institutul Național de Statistică. Distribuția populației pe grupe de vârstă "
                     "arată o îmbătrânire accentuată. Dispersia veniturilor între regiuni a crescut, "
                     "iar densitatea populației este mai mare în zonele urbane. Eșantionul cuprinde "
                     "12000 de gospodării; statistica rezultată urmează o repartiție aproape normală."),
             std::string("-"));
}

TEST(golden_extension_or_name_alone_stays) {
    CHECK_EQ(verdict("IMG_PS_2025", ".jpg", ""), std::string("-"));
    CHECK_EQ(verdict("setup", ".sh", "#!/bin/bash\napt-get update\n"), std::string("-"));
    CHECK_EQ(verdict("backup", ".sql", "INSERT INTO users VALUES (1, 'ana');"), std::string("-"));
}

TEST(golden_haskell_source_file) {
    // Bare code has no course anchor: it stays (see golden_bare_code_stays).
    CHECK_EQ(verdict("tema", ".hs",
                     "-- Exercitiul 2: instante pentru clase de tipuri\n"
                     "module Main where\nimport Data.Maybe\nmain = putStrLn (show (fmap (+1) (Just 2)))"),
             std::string("PF"));
}

TEST(golden_sabd_sql_lab_file) {
    CHECK_EQ(verdict("lab3", ".sql",
                     "-- Laborator 3: cursoare\n"
                     "DECLARE v emp%ROWTYPE; BEGIN SELECT * INTO v FROM emp WHERE ROWNUM=1; "
                     "DBMS_OUTPUT.PUT_LINE(v.ename); END;"),
             std::string("SABD"));
}

TEST(golden_asc_lab_moves) {
    // Year-1 ASC lab: mentions "sisteme de operare" but must go to ASC, not SO.
    const char* text =
        "Arhitectura Sistemelor de Calcul\nLaborator - Partea 0x00\nBogdan Macovei\n"
        "Ruxandra Bălucea\nCristian Rusu\nOctombrie 2023\n3 Limbajul Assembly x86\n"
        "3.1 Registrii arhitecturii x86\n3.1.2 EFLAGS\n"
        "• veti intelege modul in care sistemul de operare interactioneaza cu un program;\n"
        "(veti putea programa sisteme de operare in timp real si sisteme de operare pentru "
        "microcontrollere);";
    CHECK_EQ(verdict("ilovepdf_merged", ".pdf", text), std::string("ASC"));
}

TEST(golden_sd_cheatsheet_moves) {
    // Year-1 Structuri de Date: graph vocabulary must not drag it into AF.
    const char* text =
        "Structuri de Date — Cheatsheet de Examen\nBST (medie) AVL Treap Hash Trie\n"
        "Cozi de priorități (heap-uri): Binar, Binomial, Fibonacci. Dijkstra: binar O(m log n).\n"
        "Nr. muchii = n − 1. Suma numărului de fii peste toate nodurile = n − 1.\n"
        "Într-un arbore binar: #frunze = #(noduri cu 2 fii)+1; vârful are adâncime 0.\n"
        "Structuri de Date — Cheatsheet";
    CHECK_EQ(verdict("cheatsheet_sd", ".pdf", text), std::string("SD"));
}

TEST(golden_so_syscalls_lab_moves) {
    // so-lab-2 style: pdftotext renders ț as "t, ", so the title phrase is useless; the
    // Unix C API vocabulary carries it.
    CHECK_EQ(verdict("so-lab-2", ".pdf",
                     "Laboratorul 2\nFunct, ii sistem\nReamintim faptul că funct, iile de sistem (syscalls) "
                     "sunt definite în sect, iunea 2 a manualului.\nssize_t read ( int d , void * buf , "
                     "size_t nbytes );\nO_RDONLY O_WRONLY O_RDWR\nif ( stat (\" foo \" , & sb )) {\n"
                     "perror (\" foo \");\nreturn errno ;\n}\nperror(3)\nmanual errno(2)."),
             std::string("SO"));
}

TEST(golden_python_docs_archive_stays) {
    // Zip entry names of the Python docs: "cursor"/"exception"/"thread" are not PL/SQL or SO.
    CHECK_EQ(verdict("python-3.14-docs-html", ".zip",
                     "python 3.14 docs html/library/curses.html python 3.14 docs html/library/sqlite3.html "
                     "cursor cursor objects cursor.execute exception exceptions.html exception "
                     "threading.html thread thread processes multiprocessing.html process"),
             std::string("-"));
}

TEST(golden_itbi_shell_lab_moves) {
    // Year-1 ITBI shell lab (same LaTeX style as the SO labs): shell vocabulary, no SO evidence.
    CHECK_EQ(verdict("lab4", ".pdf",
                     "Laboratorul 4\nShell\n1 Variabile\nVariabilele shell nu au tip (ex. întreg, caracter, "
                     "string, vector).\n$ a=2009\n$ a = 2009\nksh : a : not found\n$ echo $a\n"
                     "Comanda read poate fi folosita ca o metoda rapida de tokenizare.\n$ expr $b + 1\n"
                     "procesul parinte primeste codul de terminare. Desi shell-ul nu ia in consideratie tipurile "
                     "variabilelor, shell-ul le stocheaza ca string-uri.\n$ echo $c\n3"),
             std::string("ITBI"));
}

TEST(golden_daw_publish_lab_with_assembly) {
    CHECK_EQ(verdict("Laborator DAW 8", ".pdf",
                     "Laborator DAW: publicarea aplicatiei ASP.NET Core. The assembly is compiled automatically; "
                     "each assembly contains metadata. Configure the controller and Razor views.\n"
                     "Dezvoltarea Aplicatiilor Web – Laborator 8"),
             std::string("DAW"));
}

TEST(golden_af_closure_dijkstra_isomorphism) {
    CHECK_EQ(verdict("Seminar", ".pdf",
                     "Algoritmul Roy-Floyd calculeaza inchiderea tranzitiva a unui graf orientat; Dijkstra cu heap "
                     "pe grafuri cu muchii ponderate; izomorfism de grafuri."),
             std::string("AF"));
}

TEST(golden_sabd_hash_join_heap_tables) {
    CHECK_EQ(verdict("Laborator", ".pdf",
                     "Optimizarea cererilor in Oracle PL/SQL: hash join, tabele heap organized, cursoare explicite, "
                     "BULK COLLECT si FORALL; forma normala a schemei."),
             std::string("SABD"));
}

// ---------------------------------------------------------------------------
// All-years sorting: one realistic positive per course without one above.
// ---------------------------------------------------------------------------

TEST(golden_sai_groups_seminar) {
    CHECK_EQ(verdict("Seminar 6", ".pdf",
                     "Structuri algebrice în informatică — Seminar 6\nFie (G, ·) un grup abelian și H un subgrup "
                     "al lui G. Arătați că orice morfism de grupuri f : Z → G este determinat de f(1). "
                     "Determinați ordinul unui element din grupul simetric S4 și clasele de resturi modulo n."),
             std::string("SAI"));
}

TEST(golden_cdi_series_course) {
    CHECK_EQ(verdict("curs7", ".pdf",
                     "Calcul diferențial și integral — Cursul 7\nSerii numerice. Criteriul raportului "
                     "(d'Alembert) și criteriul radicalului (Cauchy). Serii de puteri: raza de convergență. "
                     "Formula lui Taylor cu rest Lagrange."),
             std::string("CDI"));
}

TEST(golden_tw_dom_lab_readme) {
    CHECK_EQ(verdict("README", ".md",
                     "# Laborator 7 - DOM\nFolosiți notele de curs ca să vă amintiți conceptele de bază de DOM și "
                     "JavaScript din [cursul 7](https://cs.unibuc.ro/~cechirita/tw/c7). Completați funcția drawTable pentru a genera un tabel (element html) folosind "
                     "JavaScript și DOM: document.getElementById('container').innerHTML, "
                     "addEventListener('click', ...). Fișierele draw.html, style.css și draw.js."),
             std::string("TW"));
}

TEST(golden_pa_lab_test_model) {
    CHECK_EQ(verdict("Model test laborator 2023", ".pdf",
                     "SERIILE 13, 14 și 15 – INFORMATICĂ\nMODEL DE SUBIECT PENTRU TESTUL DE LABORATOR LA DISCIPLINA "
                     "“PROGRAMAREA ALGORITMILOR”\nSubiectul 1 – 4 p.\na) Scrieți o funcție citire_numere care "
                     "returnează o listă de liste (numite subliste); se vor folosi tupluri și dicționare."),
             std::string("PA"));
}

TEST(golden_gal_course_and_scans) {
    CHECK_EQ(verdict("cheatsheet_gal", ".pdf",
                     "Geometrie și algebră liniară\n1. Forme pătratice. Forma canonică prin metoda Gauss. "
                     "Valori proprii și vectori proprii; polinomul caracteristic. Procedeul Gram-Schmidt dă o "
                     "bază ortonormată a spațiului vectorial euclidian."),
             std::string("GAL"));
    // Seminar scans with no text: the teacher's "<code>.GAL.<series>" naming is enough.
    CHECK_EQ(verdict("C3.GAL.15.2026", ".pdf", ""), std::string("GAL"));
    CHECK_EQ(verdict("GAL", ".pdf", ""), std::string("-"));
}

TEST(golden_bd_course_vs_daw) {
    CHECK_EQ(verdict("Curs_3", ".pdf",
                     "BAZE DE DATE\nCURS 3\nDIAGRAME ENTITATE-RELAȚIE\nAlgoritmul pentru proiectarea Diagramei E/R\n"
                     "1. identificarea entităţilor; stabilirea cheilor primare; cardinalitatea relațiilor.\n"
                     "https://cezarabenegui.com/ cezara.benegui@fmi.unibuc.ro\nBAZE DE DATE CURS 3"),
             std::string("BD"));
}

TEST(golden_bd_sql_lab_not_sabd) {
    CHECK_EQ(verdict("Template_Laborator4", ".txt",
                     "-- LABORATOR 4 - SAPTAMANA 6\n-- COMENZILE LMD, LDD SI LCD\nCREATE TABLE EMP_pnu AS SELECT * "
                     "FROM employees;\nALTER TABLE emp_pnu ADD CONSTRAINT pk_emp_pnu PRIMARY KEY(employee_id);\n"
                     "Pentru introducerea constrângerilor de integritate, executaţi instrucţiunile LDD; LMD: "
                     "INSERT, UPDATE, DELETE. CREATE TABLE dept_pnu ..."),
             std::string("BD"));
}

TEST(golden_lfa_pda_seminar) {
    CHECK_EQ(verdict("Tema seminar_5 (2026)", ".pdf",
                     "LFA seminar – gr 131-134, 151-152 (©MN 2026, FMI – UNIBUC)\n~ Temă seminar 5 ~\n"
                     "EX_2: Construiți câte un automat pushdown pentru fiecare limbaj dat.\n"
                     "EX_3: Construiți câte o gramatică independentă de context pentru fiecare limbaj dat."),
             std::string("LFA"));
}

TEST(golden_poo_colocviu) {
    CHECK_EQ(verdict("Colocviu_CTI_2025", ".pdf",
                     "Programare orientată pe obiecte – Test de laborator\nTimp de lucru: 90 minute\nCerințe: "
                     "ierarhie de clase cu funcții virtuale, constructor de copiere, supraîncărcarea operatorilor "
                     "<< și >>, destructor virtual."),
             std::string("POO"));
}

TEST(golden_generic_cpp_solution_stays) {
    // C++ alone is not POO: SD/AF/LFA solutions are C++ too.
    CHECK_EQ(verdict("main", ".cpp",
                     "#include <iostream>\n#include <vector>\nusing namespace std;\nint main() {\n"
                     "    int n; cin >> n; vector<int> v(n);\n    for (auto& x : v) cin >> x;\n"
                     "    cout << v.size() << endl;\n    return 0;\n}\n"),
             std::string("-"));
}

TEST(golden_lmc_prolog_lab) {
    CHECK_EQ(verdict("Laborator02", ".pdf",
                     "Laborator 2\nLogică matematică şi computaţională\nLaboratorul 2\nCuprins\n• Aritmetica în Prolog\n"
                     "• Recursivitate în Prolog\n• Liste în Prolog\nMaterial suplimentar: Learn Prolog Now!"),
             std::string("LMC"));
}

TEST(golden_ia_search_course) {
    CHECK_EQ(verdict("curs3_ia", ".pdf",
                     "Inteligență artificială — Curs 3\nCăutare informată. Algoritmul A*: f(n) = g(n) + h(n). "
                     "O euristică admisibilă nu supraestimează costul până la nodul scop. Spațiul stărilor, "
                     "starea scop, arborele de căutare. Jocuri: minimax și retezarea alpha-beta."),
             std::string("IA"));
}

TEST(golden_aa_convex_hull) {
    CHECK_EQ(verdict("Curs 4", ".pdf",
                     "Algoritmi avansați — Curs 4. Geometrie computațională: acoperirea convexă a unei mulțimi de "
                     "puncte (Graham scan, Jarvis march). Testul de orientare: viraj la stânga sau viraj la dreapta. "
                     "Triangularea poligoanelor; diagrama Voronoi."),
             std::string("AA"));
}

TEST(golden_flp_lambda_calculus) {
    CHECK_EQ(verdict("curs5", ".pdf",
                     "Fundamentele limbajelor de programare\nLambda-calcul fără tipuri: α-echivalență, "
                     "β-reducție, forma normală. Strategii de evaluare: call-by-name și call-by-value. "
                     "Numeralii Church. Semantica operațională small-step pentru limbajul IMP."),
             std::string("FLP"));
}

TEST(golden_mds_course) {
    CHECK_EQ(verdict("MDS_curs2", ".pdf",
                     "Metode de dezvoltare software — Curs 2\nModelul în cascadă vs. metodologii agile. Scrum: "
                     "product backlog, sprint planning, daily standup, retrospectivă. Integrare continuă cu "
                     "GitHub Actions."),
             std::string("MDS"));
}

TEST(golden_afia_regression_lab) {
    CHECK_EQ(verdict("lab4", ".ipynb",
                     "Algoritmi fundamentali pentru inteligența artificială — Laborator 4\nRegresie liniară și "
                     "regresie logistică. Coborâre pe gradient (gradient descent) pentru funcția de pierdere. "
                     "from sklearn.model_selection import train_test_split; setul de antrenare și validare "
                     "încrucișată."),
             std::string("AFIA"));
}

TEST(golden_paoj_java_lab) {
    CHECK_EQ(verdict("Lab3", ".java",
                     "// Laborator 3: clase interne si clase anonime\n"
                     "import java.util.ArrayList;\nimport java.util.HashMap;\npublic class Main {\n"
                     "    public static void main(String[] args) {\n        ArrayList<Integer> v = new ArrayList<>();\n"
                     "        System.out.println(v.size());\n    }\n}\n"),
             std::string("PAOJ"));
    CHECK_EQ(verdict("curs1_paoj", ".pdf",
                     "Programare avansată pe obiecte în Java — Curs 1. JVM, JDK, compilare și rulare. "
                     "Clase, interfețe (implements), clase interne și clase anonime."),
             std::string("PAOJ"));
}

TEST(golden_cc_complexity_course) {
    CHECK_EQ(verdict("curs8", ".pdf",
                     "Calculabilitate și complexitate — Curs 8\nClasa NP. Reduceri polinomiale. Teorema Cook-Levin: "
                     "SAT este NP-complet. Problema opririi este indecidabilă (mașina Turing universală)."),
             std::string("CC"));
}

TEST(golden_is_requirements_course) {
    CHECK_EQ(verdict("Curs 3", ".pdf",
                     "Inginerie software — Curs 3\nSpecificarea cerințelor: cerințe funcționale și cerințe "
                     "nefuncționale. Diagrama cazurilor de utilizare și diagrame de secvență UML. Estimarea "
                     "costurilor cu COCOMO."),
             std::string("IS"));
}

TEST(golden_ssi_crypto_course) {
    CHECK_EQ(verdict("SSI_curs6", ".pdf",
                     "Securitatea sistemelor informatice — Curs 6\nCriptografie cu cheie publică: RSA, schimbul de "
                     "chei Diffie-Hellman, semnături digitale și certificate digitale (PKI). Atacuri: SQL injection, "
                     "XSS, buffer overflow."),
             std::string("SSI"));
}

TEST(golden_pa_caesar_exercise_not_ssi) {
    // Caesar-cipher exercises are classic Python (PA) homework, not security material.
    CHECK_EQ(verdict("tema", ".py",
                     "# Cifrul lui Cezar: criptare si decriptare\ndef cripteaza(text, k):\n    return ''.join(chr(...))\n"
                     "# decriptare prin forta bruta; cifrul Vigenere ramane tema"),
             std::string("-"));
}

TEST(golden_elective_crypto_stays) {
    // Year-3 elective "Protocoale criptografice" must not land in SSI.
    CHECK_EQ(verdict("curs2", ".pdf",
                     "Protocoale criptografice — Curs 2. Protocoale de schimb de chei: Diffie-Hellman, semnături "
                     "digitale, criptografie cu chei publice (RSA)."),
             std::string("-"));
}

TEST(golden_bare_code_stays) {
    // Source files with no course-specific (anchor) words stay in Downloads, however
    // much generic Haskell / PL/SQL / Java they contain: a wrong move costs more.
    CHECK_EQ(verdict("tema", ".hs",
                     "module Main where\nimport Data.Maybe\nmain = putStrLn (show (fmap (+1) (Just 2)))"),
             std::string("-"));
    CHECK_EQ(verdict("lab3", ".sql",
                     "DECLARE v emp%ROWTYPE; BEGIN SELECT * INTO v FROM emp WHERE ROWNUM=1; "
                     "DBMS_OUTPUT.PUT_LINE(v.ename); END;"),
             std::string("-"));
    CHECK_EQ(verdict("Lab3", ".java",
                     "import java.util.ArrayList;\nimport java.util.HashMap;\npublic class Main {\n"
                     "    public static void main(String[] args) {\n        ArrayList<Integer> v = new ArrayList<>();\n"
                     "        System.out.println(v.size());\n    }\n}\n"),
             std::string("-"));
}

TEST(golden_core_titles_not_blocked_by_elective_decoys) {
    // Elective titles that contain (or resemble) a core title must not catch the core course.
    CHECK_EQ(verdict("curs3_ia", ".pdf",
                     "Inteligență artificială — Curs 3. Căutare informată: algoritmul A*, euristică admisibilă, "
                     "spațiul stărilor, starea scop. Minimax și retezarea alpha-beta."),
             std::string("IA"));
    CHECK_EQ(verdict("Curs 4", ".pdf",
                     "Algoritmi avansați — Curs 4. Algoritmi de aproximare pentru grafuri: vertex cover, factorul "
                     "de aproximare. Geometrie computațională: acoperirea convexă."),
             std::string("AA"));
    CHECK_EQ(verdict("Curs 2", ".pdf",
                     "Inginerie software — Curs 2. Specificarea cerințelor, cerințe nefuncționale, diagrama "
                     "cazurilor de utilizare."),
             std::string("IS"));
    CHECK_EQ(verdict("so-lab-4", ".pdf",
                     "Laboratorul 4. Procese. În mediile UNIX, funcția de sistem fork(2) creează un proces copil; "
                     "procesul copil primește alt pid. waitpid(2), execve(2)."),
             std::string("SO"));
}

// ---------------------------------------------------------------------------
// Negative goldens from the review: synthetic look-alikes that used to move.
// ---------------------------------------------------------------------------

struct Negative { const char* was; const char* name; const char* ext; const char* text; };

static void check_negatives(std::initializer_list<Negative> cases) {
    for (const Negative& c : cases) {
        const std::string v = verdict(c.name, c.ext, c.text);
        if (v != "-") std::printf("  %s (was %s) -> %s\n", c.name, c.was, v.c_str());
        CHECK_EQ(v, std::string("-"));
    }
}

TEST(golden_review_english_lookalikes_stay) {
    check_negatives({
        {"SSI", "article1", ".txt",
         "How we hardened our web app after a pentest. An external pentest found a reflected cross-site "
         "scripting bug, a SQL injection in a legacy endpoint and an outdated OpenSSL build. We rotated our "
         "TLS certificates, enabled two-factor authentication, scanned for known vulnerabilities, and assume "
         "a buffer overflow somewhere in your C dependencies."},
        {"TW", "gsoc_proposal", ".md",
         "# GSoC proposal: faster CSS selector matching\nI have used HTML, CSS and JavaScript for four years. "
         "Every DOM mutation re-runs matching. I will add a Bloom filter of ancestor classes, benchmark "
         "querySelectorAll on large DOM trees, and test flexbox and grid layout."},
        {"TW", "webdev_readme", ".md",
         "# Todo App\nA simple todo list built with vanilla JavaScript, HTML and CSS. Uses the DOM API to render "
         "items (JavaScript). Styled with plain CSS and flexbox. Data saved with localStorage. Open index.html; "
         "the JavaScript lives in app.js, styles in style.css."},
        {"SD", "lecture-notes", ".txt",
         "CS 61B Data Structures, Spring 2024 - Lecture 21: Balanced search trees. Binary search trees, "
         "B-trees (2-3 trees), left-leaning red black trees, rotations. Next week: hash tables, heaps and "
         "priority queues, tries. Project 2 (a linked list deque) is due Friday."},
        {"AFIA", "mlblog", ".txt",
         "Why your model overfits. You trained a neural network: classic overfitting. Try regularization, "
         "dropout, k-fold cross validation. Gradient descent with a high learning rate oscillates. Compare "
         "against logistic regression or a decision tree. Backpropagation will memorize noise."},
        {"PAOJ", "springguide", ".txt",
         "Building a REST service with Spring Boot. You need JDK 17 and Gradle or Maven. Create a Java record "
         "and a @RestController. The main class has a public static void main(String[] args) method calling "
         "SpringApplication.run(). Run the tests with JUnit."},
        {"POO", "shapes", ".cpp",
         "#include <iostream>\n#include <memory>\nclass Shape {\nprotected:\n double x, y;\npublic:\n"
         " virtual ~Shape() = default;\n virtual double area() const = 0;\n friend std::ostream& operator<<"
         "(std::ostream& os, const Shape& s) { return os << s.area(); }\n};\nclass Circle : public Shape {\n"
         " double area() const override { return 3.14 * r * r; }\n};\nint main() { std::vector<std::shared_ptr"
         "<Shape>> v; auto u = std::unique_ptr<Shape>(new Circle(3)); std::cout << *u << std::endl; }"},
        {"SD", "interview_prep", ".txt",
         "Top 50 coding interview questions. Implement a linked list and reverse it. Hash table collisions. "
         "Binary search tree insertion; AVL rotations; red black trees; tries and prefix tree. Segment tree for "
         "RMQ, Fenwick tree (binary indexed tree), sparse table, LCA. Sorting algorithms: quicksort, mergesort, "
         "heapsort, counting sort, radix sort. Stacks, queues, deques, heaps, skip lists, bloom filters."},
        {"ITBI", "linux_guide", ".txt",
         "Linux command line cheat sheet: ls, cd, chmod, chown, grep, awk, sed, find, ssh, scp, ftp, crontab, "
         "netstat, ifconfig. Shell scripting with bash. TCP/IP basics, IP addresses. git clone. fork, exec, "
         "pipe, signals, processes and threads, file descriptors, mmap, semaphores, mutexes, deadlock."},
        {"SD", "job_ad", ".txt",
         "Junior Software Engineer - Bucharest. C++ (STL, virtual functions, shared_ptr and unique_ptr), SQL "
         "(primary key, foreign key, group by, create table), Linux (bash, ssh, grep, git), JavaScript, HTML, "
         "CSS. Data structures (hash table, linked list, BST, AVL) and algorithms (quicksort, mergesort, "
         "backtracking, greedy). Python, Java, machine learning, neural networks, RSA, AES, TLS is a plus."},
        {"PF", "monads", ".txt",
         "A gentle introduction to monads. If you have written some Haskell you have used monads: IO, Maybe "
         "and lists are all monads. return and bind (>>=). Understand functors (things you can fmap over) and "
         "applicatives. do-notation. A small parser with the State monad, pattern matching and foldr."},
        {"PAOJ", "Head First Java", ".pdf", "Chapter 1. Getting started. Welcome to the book."},
        {"PF", "Learn You a Haskell", ".pdf", "Chapter 1. Getting started. Welcome to the book."},
        {"PF", "Learn You a Haskell for Great Good", ".pdf",
         "Learn You a Haskell: functional programming with monads, functors, applicatives, type classes, "
         "lazy evaluation, pattern matching, foldr, lambda calculus, currying. GHC and cabal."},
    });
}

TEST(golden_review_electives_and_excluded_courses_stay) {
    check_negatives({
        {"LFA", "curs2", ".pdf",
         "Fundamentele proiectării compilatoarelor - Cursul 2\nAnaliza lexicală. Expresii regulate și automate "
         "finite: construcția Thompson (AFN), conversia AFN -> AFD. Gramatici independente de context; "
         "analiza sintactică LL(1) și LR."},
        {"AF", "curs6", ".pdf",
         "Algoritmica avansată a grafurilor - Curs 6\nFluxuri în rețele: Ford-Fulkerson, Edmonds-Karp, cuplaj "
         "maxim în grafuri bipartite, arbori parțiali de cost minim (Kruskal, Prim), drumuri minime Dijkstra și "
         "Bellman-Ford, componente tare conexe, sortare topologică."},
        {"SSI", "curs3", ".pdf",
         "Elemente de securitate și logică aplicată - Curs 3\nCriptografie simetrică și asimetrică: AES, RSA, "
         "Diffie-Hellman, semnături digitale, certificate, buffer overflow, SQL injection, logica propozițională "
         "aplicată în verificarea protocoalelor."},
        {"PA", "seminar4", ".pdf",
         "Didactica predării informaticii - Seminar 4\nProiectarea unei lecții despre metoda backtracking și "
         "metoda greedy la clasa a XI-a. Divide et impera, programare dinamică, liste de liste în Python."},
        {"POO", "lab5", ".pdf",
         "Informatică pentru aducere la nivel - Laborator 5\nClase în C++: constructor, destructor, "
         "constructorul de copiere, supraîncărcarea operatorilor, funcții virtuale, moștenire, cout, STL."},
        {"CDI", "seminar2", ".pdf",
         "Matematică pentru aducere la nivel - Seminar 2\nȘiruri Cauchy, serii numerice, criteriul raportului, "
         "derivate, integrale, matrice și determinanți."},
        {"PS", "curs4", ".pdf",
         "Bazele probabiliste și statistice ale modelelor lingvistice mari - Curs 4\nVariabile aleatoare "
         "continue, distribuția normală, estimatori de verosimilitate maximă, intervale de încredere, regresie."},
        {"SO", "curs5", ".pdf",
         "Implementarea concurenței în limbaje de programare - Curs 5\nFire de execuție (threads), mutex, "
         "semafoare, deadlock, procese și fork, memorie partajată, pthread_create, pthread_join."},
        {"ITBI", "lab3", ".pdf",
         "Securizarea și Automatizarea Rețelelor pentru Întreprinderi - Laborator 3\nConfigurarea rețelelor de "
         "calculatoare: adrese IP, subrețele, rutare statică, VLAN-uri. ifconfig, netstat, ssh, scp. TCP/IP."},
        {"IS", "curs7", ".pdf",
         "Metode formale în ingineria software - Curs 7\nSpecificarea cerințelor în logică temporală, "
         "verificare și validare formală, diagrama de secvență."},
        {"IA", "curs1", ".pdf",
         "Inteligența Artificială neuro-simbolică - Curs 1\nCăutare informată, euristică admisibilă și "
         "rețele neuronale combinate cu reguli logice."},
        {"GAL", "lab4", ".pdf",
         "Grafică pe calculator - Laborator 4\nOpenGL: transformări geometrice, coordonate omogene, spațiu "
         "vectorial, baza ortonormată, proiecții, shadere."},
        {"SD", "sesiunea3", ".pdf",
         "Programare competitivă - Sesiunea 3\nCodeforces: arbori de intervale (segment tree), Fenwick, RMQ cu "
         "sparse table, LCA, programare dinamică pe biți."},
        {"ASC", "lab3", ".pdf",
         "Sisteme embedded - Laborator 3\nMicrocontrolerul ARM Cortex-M în limbaj de asamblare: registrii, "
         "porti logice, complement față de 2, memorie cache."},
    });
}

// The shipped Desktop categories, by file name and extension only.
static std::string desk(std::string_view name, std::string_view ext) {
    static const Categorizer cat(golden_cfg());
    const int c = cat.categorize(fold(name), ext);
    return c < 0 ? "-" : path_utf8(golden_cfg().categories[c].dest);
}

TEST(golden_desktop_categories_shipped) {
    CHECK(golden_cfg().non_academic == NonAcademic::Keep);  // opt-in only
    CHECK_EQ(desk("Screenshot 2026-12-01 101010", ".png"), std::string("Images\\Screenshots"));
    CHECK_EQ(desk("Captură de ecran 2026-11-30 221501", ".png"), std::string("Images\\Screenshots"));
    CHECK_EQ(desk("IMG_20261201_101010", ".jpg"), std::string("Images\\Photos"));
    CHECK_EQ(desk("WhatsApp Image 2026-11-21 at 04.22.00", ".jpeg"), std::string("Images\\Photos"));
    CHECK_EQ(desk("logo", ".svg"), std::string("Images\\Graphics"));
    CHECK_EQ(desk("meme", ".gif"), std::string("Images\\Miscellaneous"));
    CHECK_EQ(desk("film", ".mkv"), std::string("Videos"));
    CHECK_EQ(desk("melodie", ".mp3"), std::string("Audio"));
    CHECK_EQ(desk("factura_noiembrie", ".pdf"), std::string("Documents\\PDFs"));
    CHECK_EQ(desk("CV_Popescu", ".docx"), std::string("Documents\\Word"));
    CHECK_EQ(desk("buget", ".xlsx"), std::string("Documents\\Spreadsheets"));
    CHECK_EQ(desk("pitch", ".pptx"), std::string("Documents\\Presentations"));
    CHECK_EQ(desk("arhiva", ".7z"), std::string("Archives"));
    CHECK_EQ(desk("ChromeSetup", ".exe"), std::string("Installers"));
    CHECK_EQ(desk("python-3.13.1-amd64", ".exe"), std::string("Executables"));
    CHECK_EQ(desk("node-v22-x64", ".msi"), std::string("Installers"));
    CHECK_EQ(desk("main", ".cpp"), std::string("Code\\Cpp"));
    CHECK_EQ(desk("script", ".py"), std::string("Code\\Python"));
    CHECK_EQ(desk("index", ".html"), std::string("Code\\Web"));
    CHECK_EQ(desk("Discord", ".lnk"), std::string("Shortcuts"));
    CHECK_EQ(desk("ceva", ".xyz"), std::string("-"));
    CHECK_EQ(desk("ceva", ""), std::string("-"));
}

// Course-typed files never qualify for the Desktop, even without an anchor.
TEST(golden_course_extensions_are_academic_evidence) {
    const Config& cfg = golden_cfg();
    static const Classifier clf(cfg);
    for (std::string_view ext : {".hs", ".java", ".asm", ".r", ".cs", ".plsql"}) {
        const Decision d = clf.classify(fold("solutie"), ext, fold("x = 1"));
        CHECK(!no_academic_evidence(cfg, d, ext));
    }
    const Decision d = clf.classify(fold("solutie"), ".cpp", fold("int main() { return 0; }"));
    CHECK(no_academic_evidence(cfg, d, ".cpp"));
}

// Shipped defaults: no AI, no remote endpoint, nothing moved without review.
TEST(golden_shipped_ai_and_semantic_defaults_are_safe) {
    const Config& cfg = golden_cfg();
    CHECK_EQ(cfg.ai_provider, std::string("none"));
    CHECK(!cfg.ai_allow_remote);
    CHECK(!cfg.semantic_auto_move);
    CHECK(cfg.ai_api_key_env.empty());
}
