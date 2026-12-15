#include "check.hpp"
#include "classifier.hpp"
#include "fold.hpp"

using namespace fsolve;

static std::string verdict(std::string_view name, std::string_view ext, std::string_view text) {
    static const Config cfg = load_config(FSOLVE_SOURCE_DIR "/config/subjects.cfg");
    static const Classifier clf(cfg);
    const Decision d = clf.classify(fold(name), ext, fold(text));
    return d.subject < 0 ? "-" : cfg.subjects[d.subject].code;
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
    CHECK_EQ(verdict("tema", ".hs",
                     "module Main where\nimport Data.Maybe\nmain = putStrLn (show (fmap (+1) (Just 2)))"),
             std::string("PF"));
}

TEST(golden_sabd_sql_lab_file) {
    CHECK_EQ(verdict("lab3", ".sql",
                     "DECLARE v emp%ROWTYPE; BEGIN SELECT * INTO v FROM emp WHERE ROWNUM=1; "
                     "DBMS_OUTPUT.PUT_LINE(v.ename); END;"),
             std::string("SABD"));
}
