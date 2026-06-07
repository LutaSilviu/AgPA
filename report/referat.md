# Simulator paralel distribuit cu MPI pentru Conway's Game of Life

## Rezumat

Acest proiect implementeaza si analizeaza un simulator paralel distribuit pentru
Conway's Game of Life, folosind C++17, OpenMPI si Docker. Scopul proiectului
este rularea automatelor celulare pe grile 2D mari, cu memorie distribuita si
schimb de halo intre procese. Implementarea contine o varianta seriala, folosita
ca referinta de corectitudine, si o varianta MPI, in care grila este impartita
pe randuri intre procese.

Solutia foloseste o descompunere 1D row-wise, memorie contigua
`std::vector<uint8_t>`, comunicatii non-blocking cu `MPI_Irecv` si `MPI_Isend`,
validare bit-cu-bit fata de varianta seriala si masuratori de performanta cu
`MPI_Wtime`. Proiectul este impachetat intr-un mediu Docker, astfel incat poate
fi rulat pe Windows fara instalare locala de Linux sau OpenMPI.

## 1. Introducere

Conway's Game of Life este un automat celular bidimensional propus de John
Conway si popularizat de Martin Gardner. Desi regulile locale sunt simple,
sistemul poate produce comportamente complexe, inclusiv oscilatoare, structuri
care se deplaseaza si configuratii aparent haotice.

Grila este formata din celule care pot avea doua stari:

```text
0 = celula moarta
1 = celula vie
```

La fiecare generatie, starea unei celule este determinata de numarul de vecini
vii din cele 8 pozitii din jurul ei. Regulile sunt:

- o celula vie cu 2 sau 3 vecini vii supravietuieste;
- o celula vie cu mai putin de 2 vecini vii moare prin subpopulare;
- o celula vie cu mai mult de 3 vecini vii moare prin suprapopulare;
- o celula moarta cu exact 3 vecini vii devine vie.

Din punct de vedere computational, problema este un stencil 2D: fiecare celula
din generatia urmatoare depinde doar de o vecinatate locala din generatia
curenta. Aceasta proprietate o face potrivita pentru paralelizare prin
descompunere de domeniu.

## 2. Reprezentarea grilei si algoritmul serial

Grila logica are dimensiunea:

```text
rows x cols
```

In implementare, grila nu este stocata ca `vector<vector<uint8_t>>`, deoarece
aceasta reprezentare produce alocari multiple si acces mai putin predictibil in
memorie. In schimb, proiectul foloseste un singur vector contiguu:

```cpp
std::vector<std::uint8_t> cells;
```

Accesul la elementul de pe randul `row` si coloana `col` se face cu formula:

```cpp
cells[row * cols + col]
```

Aceasta alegere are trei avantaje:

- datele sunt mai prietenoase cu memoria cache;
- bufferul poate fi transmis direct catre MPI;
- operatiile `MPI_Scatterv` si `MPI_Gatherv` pot lucra cu zone contigue.

Varianta seriala initializeaza intreaga grila, apoi ruleaza un numar fix de
generatii. Pentru a evita modificarea grilei curente in timp ce inca este
folosita pentru calculul vecinilor, se folosesc doua buffere:

```text
current = generatia curenta
next    = generatia urmatoare
```

Dupa fiecare generatie, cele doua buffere sunt interschimbate. Complexitatea
timp a algoritmului serial este:

```text
O(rows * cols * generations)
```

Complexitatea spatiala este:

```text
O(rows * cols)
```

deoarece se pastreaza doua grile de aceeasi dimensiune.

## 3. Conditii la frontiera

Grila este toroidala. Asta inseamna ca marginile se continua circular:

```text
sus de randul 0              = ultimul rand
jos de ultimul rand          = randul 0
stanga de coloana 0          = ultima coloana
dreapta de ultima coloana    = coloana 0
```

Aceasta conditie elimina cazurile speciale de margine si face ca fiecare celula
sa aiba intotdeauna 8 vecini. In cod, aceasta logica este implementata prin
functia de wrap, care transforma un index iesit din interval in indexul
corespunzator de la celalalt capat al grilei.

## 4. Proiectarea paralela cu MPI

Implementarea MPI foloseste memorie distribuita. Fiecare proces MPI detine doar
o parte din grila globala. Strategia aleasa este descompunerea 1D pe randuri.

Exemplu pentru 4 procese:

```text
Rank 0 -> primele randuri
Rank 1 -> urmatorul bloc de randuri
Rank 2 -> urmatorul bloc de randuri
Rank 3 -> ultimele randuri
```

Nu se foloseste descompunere 2D carteziana. Alegerea unei descompuneri 1D
simplifica implementarea si este suficienta pentru a demonstra conceptele
principale:

- domain decomposition;
- halo exchange;
- comunicatii non-blocking;
- validare serial vs MPI;
- masurarea timpilor de calcul si comunicatie.

Daca numarul de randuri nu este divizibil exact la numarul de procese, primele
rank-uri primesc cate un rand in plus. De exemplu, pentru 10 randuri si 3
procese:

```text
Rank 0 -> 4 randuri
Rank 1 -> 3 randuri
Rank 2 -> 3 randuri
```

Aceasta repartizare este necesara pentru a evita pierderea randurilor si pentru
a mentine o incarcare cat mai echilibrata.

## 5. Halo rows si schimbul de date

Pentru a calcula corect primul si ultimul rand local, fiecare proces are nevoie
de randuri aflate pe procese vecine. De aceea, fiecare proces aloca:

```text
local_rows + 2
```

randuri:

```text
halo_top
randuri locale reale
halo_bottom
```

La fiecare generatie, procesul trimite:

- primul rand local catre vecinul de sus;
- ultimul rand local catre vecinul de jos.

In acelasi timp, primeste:

- randul de jos al vecinului de sus in `halo_top`;
- randul de sus al vecinului de jos in `halo_bottom`.

Vecinii sunt calculati periodic:

```cpp
upRank   = (rank - 1 + size) % size;
downRank = (rank + 1) % size;
```

Astfel, rank-ul 0 are ca vecin de sus ultimul rank, iar ultimul rank are ca
vecin de jos rank-ul 0. Aceasta corespunde grilei toroidale pe directia
randurilor.

## 6. Comunicatii non-blocking si suprapunere calcul-comunicatie

Schimbul de halo este implementat cu comunicatii non-blocking:

```cpp
MPI_Irecv
MPI_Isend
MPI_Waitall
```

Ordinea executiei intr-o generatie este:

```text
1. se pornesc receive-urile pentru halo_top si halo_bottom
2. se pornesc send-urile pentru primul si ultimul rand local
3. se calculeaza randurile interioare
4. se asteapta finalizarea comunicatiei cu MPI_Waitall
5. se calculeaza primul si ultimul rand local
```

Aceasta este o optimizare importanta. Randurile interioare nu depind de halo,
deci pot fi calculate imediat. In acelasi timp, comunicatia pentru halo se poate
desfasura in fundal. Doar randurile de frontiera trebuie sa astepte datele de la
procesele vecine.

Fara aceasta suprapunere, programul ar face:

```text
comunicatie completa -> calcul complet
```

Cu suprapunere, fluxul devine:

```text
comunicatie pornita -> calcul interior -> asteptare -> calcul frontiere
```

In practica, beneficiul depinde de dimensiunea grilei si de raportul dintre
timpul de calcul si timpul de comunicatie.

## 7. Distributia si colectarea grilei

Rank-ul 0 creeaza grila initiala completa, apoi o distribuie catre procese
folosind:

```cpp
MPI_Scatterv
```

Se foloseste `Scatterv`, nu `Scatter`, deoarece fiecare proces poate primi un
numar diferit de randuri atunci cand `rows % processes != 0`.

La final, dupa toate generatiile, fiecare proces detine doar portiunea lui din
grila finala. Rank-ul 0 strange toate portiunile cu:

```cpp
MPI_Gatherv
```

Dupa colectare, rank-ul 0 salveaza rezultatul final ca imagine PGM.

## 8. Output si validare

Rezultatul final este scris ca imagine PGM binara (`P5`):

```text
0   = celula moarta, pixel negru
255 = celula vie, pixel alb
```

Corectitudinea implementarii MPI este verificata prin comparatie bit-cu-bit cu
varianta seriala. Procedura este:

```bash
./life_serial rows cols generations seed serial.pgm pattern
mpirun --allow-run-as-root -np P ./life_mpi rows cols generations seed mpi.pgm pattern
cmp serial.pgm mpi.pgm
```

Daca `cmp` nu afiseaza nimic si returneaza cod de succes, cele doua fisiere
sunt identice. Asta demonstreaza ca implementarea MPI produce acelasi rezultat
ca implementarea seriala.

Scriptul `scripts/run_small_validation.sh` ruleaza mai multe cazuri:

- random;
- glider;
- blinker;
- grila cu numar de randuri nedivizibil exact la numarul de procese.

Rezultatul asteptat este:

```text
PASS
```

## 9. Masurarea performantei

In implementarea MPI, timpul este masurat cu:

```cpp
MPI_Wtime()
```

Sunt raportate trei valori:

```text
total_time   = timpul total al simularii
comm_time    = timpul petrecut in comunicatie si asteptare
compute_time = timpul petrecut in calculul celulelor
```

Pentru ca programul paralel este limitat de cel mai lent proces, valorile finale
sunt reduse cu `MPI_Reduce` si operatorul `MPI_MAX`. Astfel, timpul raportat
este timpul maxim observat intre rank-uri, nu media.

Rezultatele sunt scrise in format CSV, pentru a putea fi analizate usor in
scripturi sau in UI-ul proiectului.

## 10. Strong scaling

Strong scaling testeaza ce se intampla cand problema ramane fixa, dar numarul
de procese creste. In proiect, configuratia implicita este:

```text
grid = 4000 x 4000
generations = 200
processes = 1, 2, 4, 8
```

Metricile calculate sunt:

```text
speedup = T1 / Tp
efficiency = speedup / p
```

unde `T1` este timpul cu un proces, iar `Tp` este timpul cu `p` procese.

Fisierul generat este:

```text
results/strong_scaling.csv
```

In momentul redactarii acestui referat, fisierul `strong_scaling.csv` din
workspace contine doar antetul, deci rularea completa trebuie pornita cu:

```bash
bash scripts/run_strong_scaling.sh
```

Dupa rulare, tabelul se completeaza cu:

```text
processes,total_time,comm_time,compute_time,speedup,efficiency
```

Interpretarea asteptata este ca timpul total scade cand numarul de procese
creste, dar eficienta nu ramane perfecta din cauza comunicatiei, sincronizarii
si dezechilibrelor mici intre procese.

## 11. Weak scaling

Weak scaling testeaza ce se intampla cand dimensiunea problemei creste
proportional cu numarul de procese. In acest caz, fiecare proces primeste
aproximativ aceeasi cantitate de lucru, iar ideal timpul total ar trebui sa
ramana relativ constant.

Fisierul `results/weak_scaling.csv` contine urmatoarele masuratori:

| Procese | Randuri | Coloane | Timp total (s) | Comunicare (s) | Calcul (s) |
|---:|---:|---:|---:|---:|---:|
| 1 | 1000 | 4000 | 13.8746 | 0.0033556 | 13.8711 |
| 2 | 2000 | 4000 | 15.5610 | 0.2081620 | 15.3932 |
| 4 | 4000 | 4000 | 18.6393 | 0.8741070 | 17.9267 |
| 8 | 8000 | 4000 | 25.2612 | 0.9526930 | 24.7781 |

Se observa ca timpul total creste odata cu numarul de procese, desi volumul de
date per proces este mentinut aproximativ constant. Acest lucru poate fi
explicat prin:

- costul comunicatiei intre procese;
- costul sincronizarilor la fiecare generatie;
- overhead-ul MPI pe masina locala/Docker;
- faptul ca procesele ruleaza pe acelasi sistem fizic, nu pe noduri dedicate de
  cluster;
- costul suplimentar al accesului la memorie si al scheduling-ului local.

Totusi, timpul de comunicatie ramane semnificativ mai mic decat timpul de
calcul, ceea ce arata ca pentru dimensiunile testate calculul celulelor domina
executia.

## 12. UI pentru inspectarea rezultatelor

Proiectul include si un dashboard web simplu. Acesta nu face parte din
algoritmul de simulare, ci este un instrument de demonstratie si verificare.

UI-ul citeste fisierele generate de programele C++:

```text
.pgm pentru imagini
.csv pentru performanta
```

Functionalitati:

- compara fisiere PGM serial vs MPI byte-cu-byte;
- afiseaza PASS/FAIL pentru cazurile de validare;
- randeaza imaginea PGM finala intr-un canvas HTML;
- afiseaza tabele si grafice pentru strong scaling si weak scaling.

Astfel, la prezentare se poate demonstra rapid ca:

- rezultatul MPI este identic cu rezultatul serial;
- grila finala poate fi inspectata vizual;
- masuratorile de performanta sunt disponibile in format tabelar si grafic.

## 13. Rulare practica

Construirea imaginii Docker:

```powershell
docker build -t mpi-life .
```

Pornirea containerului:

```powershell
docker run -it --rm -p 8000:8000 -v ${PWD}:/app mpi-life bash
```

Compilare:

```bash
make
```

Rulare seriala:

```bash
./life_serial 100 100 100 42 serial.pgm random
```

Rulare MPI:

```bash
mpirun --allow-run-as-root -np 4 ./life_mpi 100 100 100 42 mpi.pgm random
```

Validare:

```bash
cmp serial.pgm mpi.pgm && echo PASS
```

Validare automata:

```bash
bash scripts/run_small_validation.sh
```

Pornire UI:

```bash
bash scripts/serve_ui.sh
```

URL:

```text
http://localhost:8000/ui/
```

## 14. Limitari

Solutia foloseste doar descompunere 1D pe randuri. Aceasta este simpla si
potrivita pentru tema, dar la un numar foarte mare de procese o descompunere 2D
ar putea reduce volumul de comunicatie pe proces.

O alta limitare este faptul ca rank-ul 0 creeaza initial grila completa si tot
rank-ul 0 strange rezultatul final. Pentru grile extrem de mari, acest lucru
poate deveni o limita de memorie pe rank-ul 0. In cadrul proiectului, aceasta
abordare este acceptabila deoarece permite validare simpla si folosirea directa
a `MPI_Scatterv` si `MPI_Gatherv`.

De asemenea, testele sunt rulate local in Docker. Performanta observata poate fi
diferita de performanta pe un cluster real, unde procesele pot rula pe noduri
diferite, cu retea dedicata si resurse hardware mai mari.

## 15. Concluzii

Proiectul demonstreaza implementarea unui algoritm stencil 2D in memorie
distribuita folosind MPI. Conway's Game of Life este potrivit pentru aceasta
analiza deoarece fiecare celula depinde doar de vecinii locali, iar comunicatia
necesara intre procese este limitata la randurile de frontiera.

Implementarea seriala ofera o referinta clara de corectitudine. Implementarea
MPI imparte grila pe randuri, foloseste halo rows, comunica non-blocking cu
vecinii si suprapune calculul interior cu comunicatia. Rezultatul final este
validat bit-cu-bit fata de varianta seriala, iar performanta este analizata prin
strong scaling si weak scaling.

Solutia este complet rulabila pe Windows prin Docker Desktop si OpenMPI, fara
instalare directa de Linux pe sistemul gazda. In plus, dashboard-ul web ajuta la
prezentarea rezultatelor intr-o forma usor de verificat vizual.

## Bibliografie

1. M. Gardner, "Mathematical Games: The fantastic combinations of John Conway's
   new solitaire game Life", Scientific American, 1970.
2. MPI Forum, "MPI: A Message-Passing Interface Standard".
3. OpenMPI Documentation, proiectul OpenMPI.
4. P. Balaji, W. Gropp, R. Thakur, "Mlife2d - A simple, parallel implementation
   of Conway's Game of Life", Argonne National Laboratory.
5. F. B. Kjolstad, M. Snir, "Ghost Cell Pattern", ParaPLoP, 2010.
