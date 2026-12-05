#define _DEFAULT_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#define CREER_DOSSIER(d) _mkdir(d)
#else
#include <sys/stat.h>
#define CREER_DOSSIER(d) mkdir(d, 0755)
#endif

/* ======================================================================
   TYPES ET STRUCTURES DE DONNÉES
   ====================================================================== */
/* ==== Énumérations communes ==== */
typedef enum { EN_SERVICE, EN_PANNE, EN_MAINTENANCE, HORS_SERVICE } EtatEquipement;
typedef enum { BASSE = 1, MOYENNE, HAUTE, URGENTE } Priorite;
typedef enum { EN_ATTENTE, PLANIFIEE, EN_COURS, CLOTUREE, ANNULEE } StatutDemande;
typedef enum { CORRECTIVE, PREVENTIVE } TypeMaintenance;
typedef enum { REPARE, REPARE_PARTIEL, NON_REPARABLE } Resultat;
typedef enum { DISPONIBLE, OCCUPE, ABSENT } DispoTechnicien;

typedef struct { int jour, mois, annee, heure, minute; } Date;

/* ==== Module 1 : équipements ==== */
typedef struct Equipement {
    int    id;
    char   code[16];
    char   nom[50];
    char   categorie[30];
    char   localisation[50];
    Date   mise_en_service;
    EtatEquipement etat;
    int    criticite;          /* 1 = faible ... 3 = critique */
    int    nb_pannes;
    struct Equipement *suivant;
} Equipement;
typedef struct { Equipement *tete; int taille; } ListeEquipements;

/* ==== Module 2 : demandes ==== */
typedef struct Demande {
    int    id;
    int    id_equipement;
    char   demandeur[40];
    char   description[200];
    Date   date_creation;
    Priorite priorite;
    TypeMaintenance type;
    StatutDemande statut;
    struct Demande *suivant;
} Demande;
typedef struct { Demande *tete; int taille; } ListeDemandes;

/* ==== Module 3 : file des interventions ====
   File FIFO classique (tete / queue) : on enfile en queue, on défile en tête.
   La file de priorité est un tableau de 4 files FIFO, une par niveau de priorité :
   on sert toujours la file non vide de plus haut niveau, et l'ordre d'arrivée
   est respecté à l'intérieur d'un même niveau. */
typedef struct NoeudFile {
    Demande *demande;          /* pointe vers la demande, pas de copie */
    struct NoeudFile *suivant;
} NoeudFile;
typedef struct { NoeudFile *tete, *queue; int taille; } File;

#define NB_NIVEAUX 4
typedef struct {
    File niveaux[NB_NIVEAUX];  /* niveaux[0] = URGENTE ... niveaux[3] = BASSE */
    int  taille;               /* nombre total de demandes en attente */
} FilePriorite;

/* ==== Arbre binaire de recherche : index des équipements par code ==== */
typedef struct NoeudArbre {
    Equipement *equipement;    /* pointe vers le noeud de la liste, pas de copie */
    struct NoeudArbre *gauche, *droite;
} NoeudArbre;
typedef struct { NoeudArbre *racine; int taille; } ArbreEquipements;

/* ==== Pile d'annulation des suppressions ==== */
typedef enum { SUPPR_EQUIPEMENT, SUPPR_TECHNICIEN, SUPPR_PIECE } TypeAction;
typedef struct ElementPile {
    TypeAction type;
    void      *donnee;         /* Equipement*, Technicien* ou Piece* retiré de sa liste */
    struct ElementPile *suivant;
} ElementPile;
typedef struct { ElementPile *sommet; int taille; } Pile;

/* ==== Modules 4 et 5 : opérations / historique ==== */
typedef struct Operation {
    int    id;
    int    id_demande;
    int    id_equipement;
    int    id_technicien;
    Date   debut, fin;
    int    cloturee;           /* 0 = en cours, 1 = terminée */
    int    duree_min;
    char   travaux[200];
    float  cout_main_oeuvre;
    float  cout_pieces;
    Resultat resultat;
    struct Operation *suivant;
} Operation;
typedef struct { Operation *tete; int taille; } ListeOperations;

typedef struct {
    int   nb_equipements, nb_operations, nb_demandes_ouvertes;
    int   par_priorite[5];     /* index = Priorite (1..4) */
    int   par_etat[4];         /* index = EtatEquipement */
    float mttr_min;
    float cout_total;
    float taux_disponibilite;
} Statistiques;

/* ==== Module complémentaire A : techniciens ==== */
typedef struct Technicien {
    int    id;
    char   nom[40], prenom[40];
    char   specialite[30];     /* même vocabulaire que Equipement.categorie */
    DispoTechnicien dispo;
    int    nb_interventions;
    int    minutes_travaillees;
    struct Technicien *suivant;
} Technicien;
typedef struct { Technicien *tete; int taille; } ListeTechniciens;

/* ==== Module complémentaire B : stock de pièces ==== */
typedef struct Piece {
    int    id;
    char   reference[20];
    char   designation[50];
    int    quantite;
    int    seuil_alerte;
    float  prix_unitaire;
    struct Piece *suivant;
} Piece;
typedef struct { Piece *tete; int taille; } ListePieces;

typedef struct Mouvement {
    int  id_piece, id_operation, quantite;   /* quantite < 0 = sortie */
    Date date;
    struct Mouvement *suivant;
} Mouvement;
typedef struct { Mouvement *tete; int taille; } ListeMouvements;

/* ==== Module complémentaire C : maintenance préventive ==== */
typedef struct Plan {
    int    id, id_equipement;
    char   tache[100];
    int    periodicite_jours;
    Date   prochaine_echeance;
    struct Plan *suivant;
} Plan;
typedef struct { Plan *tete; int taille; } ListePlans;

/* ==== Contexte global de l'application ==== */
typedef struct {
    int equipement, demande, operation, technicien, piece, plan;
} Compteurs;   /* prochain identifiant libre par entité */

typedef struct {
    ListeEquipements equipements;
    ArbreEquipements index_equipements;   /* ABR par code, pointe vers la liste */
    ListeDemandes    demandes;
    FilePriorite     file;
    ListeOperations  historique;
    ListeTechniciens techniciens;
    ListePieces      stock;
    ListeMouvements  mouvements;
    ListePlans       plans;
    Pile             annulations;         /* pile des dernières suppressions */
    Compteurs        ids;
} Application;

/* ======================================================================
   PROTOTYPES DE TOUS LES SOUS-PROGRAMMES
   ====================================================================== */

/* --- DATES --- */
Date date_maintenant(void);
int  comparer_dates(Date a, Date b);          /* <0 si a<b, 0 si égales, >0 si a>b */
int  diff_minutes(Date a, Date b);            /* b - a en minutes */
Date ajouter_jours(Date d, int jours);
int  date_valide(Date d);
void date_vers_texte(Date d, char *buf, int taille);   /* "JJ/MM/AAAA HH:MM" */
int  texte_vers_date(const char *txt, Date *d);

/* --- SAISIES ET AFFICHAGE --- */
int   lire_entier(const char *msg, int min, int max);
float lire_reel(const char *msg, float min, float max);
void  lire_chaine(const char *msg, char *buf, int taille);
Date  lire_date(const char *msg);
int   confirmer(const char *msg);                 /* 1 = oui */
void  copier_chaine(char *dest, const char *src, int taille);
void  pause_ecran(void);

const char *texte_etat(EtatEquipement e);
const char *texte_priorite(Priorite p);
const char *texte_statut(StatutDemande s);
const char *texte_type(TypeMaintenance t);
const char *texte_resultat(Resultat r);
const char *texte_dispo(DispoTechnicien d);

/* --- MODULE 1 : GESTION DES ÉQUIPEMENTS (liste chaînée) --- */
void        init_equipements(ListeEquipements *l);
Equipement *creer_equipement(int id, const char *code, const char *nom, const char *cat,
                             const char *loc, Date d, int criticite);
int         ajouter_equipement(ListeEquipements *l, ArbreEquipements *index, Equipement *e);
Equipement *rechercher_equipement(const ListeEquipements *l, int id);
Equipement *rechercher_equipement_code(const ArbreEquipements *index, const char *code);
int         modifier_equipement(Equipement *e, const char *nom, const char *loc, int criticite);
int         changer_etat_equipement(Equipement *e, EtatEquipement nouvel);
Equipement *retirer_equipement(ListeEquipements *l, ArbreEquipements *index, int id, const ListeDemandes *d);
void        afficher_equipements_tries(const ArbreEquipements *index);
void        afficher_equipement(const Equipement *e);
void        afficher_equipements(const ListeEquipements *l, int filtre_etat);
void        afficher_entete_equipements(void);
void        liberer_equipements(ListeEquipements *l, ArbreEquipements *index);

/* --- ARBRE BINAIRE DE RECHERCHE DES ÉQUIPEMENTS --- */
/* Arbre binaire de recherche des équipements, ordonné par code (strcmp). */
void        init_arbre(ArbreEquipements *a);
int         inserer_arbre(ArbreEquipements *a, Equipement *e);          /* 0 si le code existe déjà */
Equipement *rechercher_arbre(const ArbreEquipements *a, const char *code);
int         supprimer_arbre(ArbreEquipements *a, const char *code);
void        parcours_infixe(const NoeudArbre *n, void (*traiter)(const Equipement *));
int         hauteur_arbre(const NoeudArbre *n);
int         compter_prefixe(const NoeudArbre *n, const char *prefixe, void (*traiter)(const Equipement *));
void        liberer_arbre(ArbreEquipements *a);

/* --- MODULE 2 : GESTION DES DEMANDES --- */
void     init_demandes(ListeDemandes *l);
Demande *creer_demande(int id, int id_eq, const char *demandeur, const char *desc,
                       Priorite p, TypeMaintenance t);
int      ajouter_demande(ListeDemandes *l, Demande *d);      /* ajout brut (chargement) */
int      enregistrer_demande(Application *app, Demande *d);  /* ajout + règles métier */
Demande *rechercher_demande(const ListeDemandes *l, int id);
int      modifier_priorite(Application *app, int id, Priorite p);
int      annuler_demande(Application *app, int id);
int      demande_ouverte_pour(const ListeDemandes *l, int id_eq, TypeMaintenance t);
void     afficher_demande(const Demande *d);
void     afficher_demandes(const ListeDemandes *l, int filtre_statut);
void     liberer_demandes(ListeDemandes *l);

/* --- MODULE 3 : FILE DES INTERVENTIONS (files FIFO par priorité) --- */
/* --- File FIFO classique --- */
void     init_file_fifo(File *f);
int      enfiler_fifo(File *f, Demande *d);       /* ajout en queue, O(1) */
Demande *defiler_fifo(File *f);                   /* retrait en tête, O(1) */
int      file_fifo_vide(const File *f);
int      retirer_fifo(File *f, int id_demande);   /* retrait d'un élément précis */

/* --- File de priorité = 4 files FIFO --- */
void     init_file(FilePriorite *f);
Priorite calculer_niveau(const Demande *d, const Equipement *e);
int      enfiler(FilePriorite *f, Demande *d, Priorite niveau);
Demande *defiler(FilePriorite *f);
Demande *consulter_tete(const FilePriorite *f);
int      retirer_de_file(FilePriorite *f, int id_demande);
int      est_vide(const FilePriorite *f);
void     afficher_file(const FilePriorite *f, const ListeEquipements *eq);
void     reconstruire_file(Application *app);
void     liberer_file(FilePriorite *f);

/* --- MODULE 4 : OPÉRATIONS DE MAINTENANCE --- */
#define TAUX_HORAIRE 20.0f   /* coût de la main-d'oeuvre, en dinars par heure */

void       init_operations(ListeOperations *l);
Operation *demarrer_operation(Application *app, int id_technicien);
int        ajouter_piece_operation(Application *app, Operation *op, int id_piece, int qte);
int        cloturer_operation(Application *app, int id_op, const char *travaux, Resultat r, int duree_min);
Operation *rechercher_operation(const ListeOperations *l, int id);
void       afficher_operation(const Operation *op);
void       afficher_operations_en_cours(const ListeOperations *l);
void       liberer_operations(ListeOperations *l);

/* --- MODULE 5 : HISTORIQUE ET STATISTIQUES --- */
int          archiver_operation(ListeOperations *h, Operation *op);
void         historique_equipement(const ListeOperations *h, int id_eq);
void         historique_periode(const ListeOperations *h, Date du, Date au);
Statistiques calculer_statistiques(const Application *app);
float        calculer_mttr(const ListeOperations *h, int id_eq);
void         top_equipements_pannes(const ListeEquipements *l, int n);
void         afficher_statistiques(const Statistiques *s);
int          exporter_rapport(const Application *app, const char *fichier);

/* --- MODULE COMPLÉMENTAIRE A : TECHNICIENS ET AFFECTATION --- */
void        init_techniciens(ListeTechniciens *l);
Technicien *creer_technicien(int id, const char *nom, const char *prenom, const char *specialite);
int         ajouter_technicien(ListeTechniciens *l, Technicien *t);
Technicien *rechercher_technicien(const ListeTechniciens *l, int id);
int         modifier_technicien(Technicien *t, const char *specialite);
int         changer_dispo(Technicien *t, DispoTechnicien d);
Technicien *retirer_technicien(ListeTechniciens *l, int id);
Technicien *proposer_technicien(const ListeTechniciens *l, const Equipement *e);
void        afficher_techniciens(const ListeTechniciens *l);
void        afficher_charge(const ListeTechniciens *l);
void        liberer_techniciens(ListeTechniciens *l);

/* --- MODULE COMPLÉMENTAIRE B : STOCK DE PIÈCES --- */
void   init_stock(ListePieces *l);
Piece *creer_piece(int id, const char *ref, const char *designation, int qte, int seuil, float prix);
int    ajouter_piece(ListePieces *l, Piece *p);
Piece *rechercher_piece(const ListePieces *l, int id);
Piece *retirer_piece(ListePieces *l, int id);
int    entree_stock(ListePieces *l, int id_piece, int qte);
int    sortie_stock(ListePieces *l, int id_piece, int qte, float *cout);
int    est_sous_seuil(const Piece *p);
int    nb_pieces_sous_seuil(const ListePieces *l);
void   pieces_a_commander(const ListePieces *l);
void   afficher_stock(const ListePieces *l);
int    enregistrer_mouvement(ListeMouvements *m, int id_piece, int id_op, int qte);
void   afficher_mouvements(const ListeMouvements *m, int id_piece);
void   liberer_stock(ListePieces *l);
void   liberer_mouvements(ListeMouvements *m);

/* --- MODULE COMPLÉMENTAIRE C : MAINTENANCE PRÉVENTIVE --- */
void  init_plans(ListePlans *l);
Plan *creer_plan(int id, int id_eq, const char *tache, int periodicite, Date premiere);
int   ajouter_plan(ListePlans *l, Plan *p);
int   supprimer_plan(ListePlans *l, int id);
int   generer_demandes_echues(Application *app);
void  afficher_echeancier(const ListePlans *l, const ListeEquipements *eq, int jours);
void  liberer_plans(ListePlans *l);

/* --- PILE D'ANNULATION DES SUPPRESSIONS --- */
/* --- Pile (LIFO) --- */
void init_pile(Pile *p);
int  empiler(Pile *p, TypeAction type, void *donnee);              /* ajout au sommet, O(1) */
int  depiler(Pile *p, TypeAction *type, void **donnee);            /* retrait du sommet, O(1) */
const ElementPile *sommet_pile(const Pile *p);
int  pile_vide(const Pile *p);
void afficher_pile(const Pile *p);
void liberer_pile(Pile *p);                                        /* libère aussi les données */

/* --- Utilisation : annuler la dernière suppression --- */
int  annuler_derniere_suppression(Application *app);

/* --- PERSISTANCE (FICHIERS) --- */
void init_application(Application *app);
int  charger_donnees(Application *app, const char *dossier);
int  sauvegarder_donnees(const Application *app, const char *dossier);
void liberer_application(Application *app);

/* --- MENUS --- */
void menu_principal(Application *app);
void menu_equipements(Application *app);
void menu_demandes(Application *app);
void menu_file(Application *app);
void menu_interventions(Application *app);
void menu_historique(Application *app);
void menu_techniciens(Application *app);
void menu_stock(Application *app);
void menu_preventif(Application *app);

/* ======================================================================
   DATES
   ====================================================================== */
static time_t vers_time_t(Date d) {
    struct tm t = {0};
    t.tm_mday = d.jour;
    t.tm_mon  = d.mois - 1;
    t.tm_year = d.annee - 1900;
    t.tm_hour = d.heure;
    t.tm_min  = d.minute;
    t.tm_isdst = -1;
    return mktime(&t);
}

static Date depuis_tm(const struct tm *t) {
    Date d;
    d.jour = t->tm_mday;  d.mois = t->tm_mon + 1;  d.annee = t->tm_year + 1900;
    d.heure = t->tm_hour; d.minute = t->tm_min;
    return d;
}

Date date_maintenant(void) {
    time_t now = time(NULL);
    return depuis_tm(localtime(&now));
}

int comparer_dates(Date a, Date b) {
    if (a.annee  != b.annee)  return a.annee  - b.annee;
    if (a.mois   != b.mois)   return a.mois   - b.mois;
    if (a.jour   != b.jour)   return a.jour   - b.jour;
    if (a.heure  != b.heure)  return a.heure  - b.heure;
    return a.minute - b.minute;
}

int diff_minutes(Date a, Date b) {
    return (int)(difftime(vers_time_t(b), vers_time_t(a)) / 60.0);
}

Date ajouter_jours(Date d, int jours) {
    struct tm t = {0};
    t.tm_mday = d.jour + jours; t.tm_mon = d.mois - 1; t.tm_year = d.annee - 1900;
    t.tm_hour = d.heure; t.tm_min = d.minute; t.tm_isdst = -1;
    mktime(&t);                       /* normalise la date (débordement de mois...) */
    return depuis_tm(&t);
}

int date_valide(Date d) {
    static const int jours_mois[] = {31,28,31,30,31,30,31,31,30,31,30,31};
    int max;
    if (d.annee < 1970 || d.annee > 2100 || d.mois < 1 || d.mois > 12) return 0;
    max = jours_mois[d.mois - 1];
    if (d.mois == 2 && ((d.annee % 4 == 0 && d.annee % 100 != 0) || d.annee % 400 == 0)) max = 29;
    if (d.jour < 1 || d.jour > max) return 0;
    if (d.heure < 0 || d.heure > 23 || d.minute < 0 || d.minute > 59) return 0;
    return 1;
}

void date_vers_texte(Date d, char *buf, int taille) {
    snprintf(buf, taille, "%02d/%02d/%04d %02d:%02d", d.jour, d.mois, d.annee, d.heure, d.minute);
}

int texte_vers_date(const char *txt, Date *d) {
    Date tmp = {0, 0, 0, 0, 0};
    int n = sscanf(txt, "%d/%d/%d %d:%d", &tmp.jour, &tmp.mois, &tmp.annee, &tmp.heure, &tmp.minute);
    if (n < 3 || !date_valide(tmp)) return 0;
    *d = tmp;
    return 1;
}

/* ======================================================================
   SAISIES ET AFFICHAGE
   ====================================================================== */
/* Lit une ligne ; renvoie 0 en fin de fichier. Retire le '\n' et vide le reste de la ligne. */
static int lire_ligne(char *buf, int taille) {
    size_t n;
    if (fgets(buf, taille, stdin) == NULL) { buf[0] = '\0'; return 0; }
    n = strlen(buf);
    if (n > 0 && buf[n - 1] == '\n') buf[n - 1] = '\0';
    else { int c; while ((c = getchar()) != '\n' && c != EOF) {} }
    return 1;
}

int lire_entier(const char *msg, int min, int max) {
    char buf[64], *fin;
    long v;
    for (;;) {
        printf("%s [%d-%d] : ", msg, min, max);
        if (!lire_ligne(buf, sizeof buf)) { printf("\n"); exit(0); }   /* EOF : on quitte proprement */
        errno = 0;
        v = strtol(buf, &fin, 10);
        if (fin != buf && *fin == '\0' && errno == 0 && v >= min && v <= max) return (int)v;
        printf("  Valeur invalide.\n");
    }
}

float lire_reel(const char *msg, float min, float max) {
    char buf[64], *fin;
    float v;
    for (;;) {
        printf("%s [%.2f-%.2f] : ", msg, min, max);
        if (!lire_ligne(buf, sizeof buf)) { printf("\n"); exit(0); }
        v = strtof(buf, &fin);
        if (fin != buf && *fin == '\0' && v >= min && v <= max) return v;
        printf("  Valeur invalide.\n");
    }
}

void lire_chaine(const char *msg, char *buf, int taille) {
    char *p;
    do {
        printf("%s : ", msg);
        if (!lire_ligne(buf, taille)) { printf("\n"); exit(0); }
    } while (buf[0] == '\0');
    for (p = buf; *p; p++) if (*p == ';') *p = ',';   /* ';' est le séparateur des fichiers */
}

Date lire_date(const char *msg) {
    char buf[64];
    Date d;
    for (;;) {
        printf("%s (JJ/MM/AAAA, vide = maintenant) : ", msg);
        if (!lire_ligne(buf, sizeof buf)) { printf("\n"); exit(0); }
        if (buf[0] == '\0') return date_maintenant();
        if (texte_vers_date(buf, &d)) return d;
        printf("  Date invalide.\n");
    }
}

int confirmer(const char *msg) {
    char buf[16];
    printf("%s (o/n) : ", msg);
    if (!lire_ligne(buf, sizeof buf)) return 0;
    return buf[0] == 'o' || buf[0] == 'O';
}

void copier_chaine(char *dest, const char *src, int taille) {
    strncpy(dest, src, taille - 1);
    dest[taille - 1] = '\0';
}

void pause_ecran(void) {
    char buf[8];
    printf("\nEntrée pour continuer...");
    lire_ligne(buf, sizeof buf);
}

const char *texte_etat(EtatEquipement e) {
    static const char *t[] = {"En service", "En panne", "En maintenance", "Hors service"};
    return (e >= EN_SERVICE && e <= HORS_SERVICE) ? t[e] : "?";
}
const char *texte_priorite(Priorite p) {
    static const char *t[] = {"?", "Basse", "Moyenne", "Haute", "Urgente"};
    return (p >= BASSE && p <= URGENTE) ? t[p] : "?";
}
const char *texte_statut(StatutDemande s) {
    static const char *t[] = {"En attente", "Planifiée", "En cours", "Clôturée", "Annulée"};
    return (s >= EN_ATTENTE && s <= ANNULEE) ? t[s] : "?";
}
const char *texte_type(TypeMaintenance t) { return t == PREVENTIVE ? "Préventive" : "Corrective"; }
const char *texte_resultat(Resultat r) {
    static const char *t[] = {"Réparé", "Réparé partiellement", "Non réparable"};
    return (r >= REPARE && r <= NON_REPARABLE) ? t[r] : "?";
}
const char *texte_dispo(DispoTechnicien d) {
    static const char *t[] = {"Disponible", "Occupé", "Absent"};
    return (d >= DISPONIBLE && d <= ABSENT) ? t[d] : "?";
}

/* ======================================================================
   MODULE 1 : GESTION DES ÉQUIPEMENTS (liste chaînée)
   ====================================================================== */
void init_equipements(ListeEquipements *l) { l->tete = NULL; l->taille = 0; }

Equipement *creer_equipement(int id, const char *code, const char *nom, const char *cat,
                             const char *loc, Date d, int criticite) {
    Equipement *e = malloc(sizeof *e);
    if (e == NULL) return NULL;
    e->id = id;
    copier_chaine(e->code, code, sizeof e->code);
    copier_chaine(e->nom, nom, sizeof e->nom);
    copier_chaine(e->categorie, cat, sizeof e->categorie);
    copier_chaine(e->localisation, loc, sizeof e->localisation);
    e->mise_en_service = d;
    e->etat = EN_SERVICE;
    e->criticite = (criticite < 1) ? 1 : (criticite > 3 ? 3 : criticite);
    e->nb_pannes = 0;
    e->suivant = NULL;
    return e;
}

/* Insertion en fin de liste (ordre de saisie) et dans l'arbre (index par code).
   L'arbre refuse un code en double en O(log n) au lieu de parcourir toute la liste. */
int ajouter_equipement(ListeEquipements *l, ArbreEquipements *index, Equipement *e) {
    Equipement *p;
    if (e == NULL || rechercher_equipement(l, e->id) != NULL) return 0;
    if (!inserer_arbre(index, e)) return 0;
    e->suivant = NULL;
    if (l->tete == NULL) l->tete = e;
    else {
        for (p = l->tete; p->suivant != NULL; p = p->suivant) {}
        p->suivant = e;
    }
    l->taille++;
    return 1;
}

Equipement *rechercher_equipement(const ListeEquipements *l, int id) {
    Equipement *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id == id) return p;
    return NULL;
}

/* Recherche par code dans l'arbre binaire de recherche. */
Equipement *rechercher_equipement_code(const ArbreEquipements *index, const char *code) {
    return rechercher_arbre(index, code);
}

int modifier_equipement(Equipement *e, const char *nom, const char *loc, int criticite) {
    if (e == NULL || criticite < 1 || criticite > 3) return 0;
    if (nom != NULL && nom[0] != '\0') copier_chaine(e->nom, nom, sizeof e->nom);
    if (loc != NULL && loc[0] != '\0') copier_chaine(e->localisation, loc, sizeof e->localisation);
    e->criticite = criticite;
    return 1;
}

int changer_etat_equipement(Equipement *e, EtatEquipement nouvel) {
    if (e == NULL || nouvel < EN_SERVICE || nouvel > HORS_SERVICE) return 0;
    if (nouvel == EN_PANNE && e->etat != EN_PANNE) e->nb_pannes++;
    e->etat = nouvel;
    return 1;
}

/* Retire l'équipement de la liste et de l'arbre SANS le libérer : l'appelant l'empile
   dans la pile d'annulation. Refusé (NULL) si une demande non terminée le référence. */
Equipement *retirer_equipement(ListeEquipements *l, ArbreEquipements *index, int id, const ListeDemandes *d) {
    Equipement *p = l->tete, *prec = NULL;
    const Demande *dm;
    for (dm = d->tete; dm != NULL; dm = dm->suivant)
        if (dm->id_equipement == id && dm->statut != CLOTUREE && dm->statut != ANNULEE) return NULL;
    while (p != NULL && p->id != id) { prec = p; p = p->suivant; }
    if (p == NULL) return NULL;
    if (prec == NULL) l->tete = p->suivant; else prec->suivant = p->suivant;
    p->suivant = NULL;
    l->taille--;
    supprimer_arbre(index, p->code);
    return p;
}

void afficher_equipement(const Equipement *e) {
    char d[20];
    date_vers_texte(e->mise_en_service, d, sizeof d);
    printf("%4d | %-10s | %-22s | %-14s | %-18s | %-14s | %d | %3d | %.10s\n",
           e->id, e->code, e->nom, e->categorie, e->localisation,
           texte_etat(e->etat), e->criticite, e->nb_pannes, d);
}

void afficher_entete_equipements(void) {
    printf("\n  ID | Code       | Nom                    | Catégorie      | Localisation       | État           | C | Pan | Mise en serv.\n");
    printf("-----+------------+------------------------+----------------+--------------------+----------------+---+-----+-------------\n");
}

void afficher_equipements(const ListeEquipements *l, int filtre_etat) {
    const Equipement *p;
    int n = 0;
    afficher_entete_equipements();
    for (p = l->tete; p != NULL; p = p->suivant)
        if (filtre_etat < 0 || (int)p->etat == filtre_etat) { afficher_equipement(p); n++; }
    printf("%d équipement(s).\n", n);
}

/* Parcours infixe de l'arbre : équipements triés par code, sans aucun tri. */
void afficher_equipements_tries(const ArbreEquipements *index) {
    afficher_entete_equipements();
    parcours_infixe(index->racine, afficher_equipement);
    printf("%d équipement(s), hauteur de l'arbre : %d.\n", index->taille, hauteur_arbre(index->racine));
}

void liberer_equipements(ListeEquipements *l, ArbreEquipements *index) {
    Equipement *p = l->tete, *s;
    liberer_arbre(index);
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_equipements(l);
}

/* ======================================================================
   ARBRE BINAIRE DE RECHERCHE DES ÉQUIPEMENTS
   ====================================================================== */
void init_arbre(ArbreEquipements *a) { a->racine = NULL; a->taille = 0; }

static NoeudArbre *nouveau_noeud(Equipement *e) {
    NoeudArbre *n = malloc(sizeof *n);
    if (n == NULL) return NULL;
    n->equipement = e;
    n->gauche = n->droite = NULL;
    return n;
}

/* Insertion itérative : on descend à gauche si le code est plus petit, à droite sinon. */
int inserer_arbre(ArbreEquipements *a, Equipement *e) {
    NoeudArbre **p = &a->racine;
    int c;
    if (e == NULL) return 0;
    while (*p != NULL) {
        c = strcmp(e->code, (*p)->equipement->code);
        if (c == 0) return 0;                       /* code déjà présent */
        p = (c < 0) ? &(*p)->gauche : &(*p)->droite;
    }
    *p = nouveau_noeud(e);
    if (*p == NULL) return 0;
    a->taille++;
    return 1;
}

/* Recherche en O(h) : h = hauteur de l'arbre (log n si l'arbre est équilibré). */
Equipement *rechercher_arbre(const ArbreEquipements *a, const char *code) {
    const NoeudArbre *n = a->racine;
    int c;
    while (n != NULL) {
        c = strcmp(code, n->equipement->code);
        if (c == 0) return n->equipement;
        n = (c < 0) ? n->gauche : n->droite;
    }
    return NULL;
}

/* Suppression récursive classique : 0 ou 1 enfant -> on remonte l'enfant ;
   2 enfants -> on remplace par le successeur (minimum du sous-arbre droit). */
static NoeudArbre *supprimer_noeud(NoeudArbre *n, const char *code, int *trouve) {
    int c;
    if (n == NULL) return NULL;
    c = strcmp(code, n->equipement->code);
    if (c < 0) n->gauche = supprimer_noeud(n->gauche, code, trouve);
    else if (c > 0) n->droite = supprimer_noeud(n->droite, code, trouve);
    else {
        NoeudArbre *enfant;
        *trouve = 1;
        if (n->gauche == NULL || n->droite == NULL) {
            enfant = (n->gauche != NULL) ? n->gauche : n->droite;
            free(n);
            return enfant;
        } else {
            NoeudArbre *succ = n->droite;
            while (succ->gauche != NULL) succ = succ->gauche;
            n->equipement = succ->equipement;
            n->droite = supprimer_noeud(n->droite, succ->equipement->code, trouve);
        }
    }
    return n;
}

int supprimer_arbre(ArbreEquipements *a, const char *code) {
    int trouve = 0;
    a->racine = supprimer_noeud(a->racine, code, &trouve);
    if (trouve) a->taille--;
    return trouve;
}

/* Gauche, racine, droite : visite les équipements triés par code. */
void parcours_infixe(const NoeudArbre *n, void (*traiter)(const Equipement *)) {
    if (n == NULL) return;
    parcours_infixe(n->gauche, traiter);
    traiter(n->equipement);
    parcours_infixe(n->droite, traiter);
}

int hauteur_arbre(const NoeudArbre *n) {
    int hg, hd;
    if (n == NULL) return 0;
    hg = hauteur_arbre(n->gauche);
    hd = hauteur_arbre(n->droite);
    return 1 + (hg > hd ? hg : hd);
}

/* Recherche par préfixe (ex. "PC-") : on n'explore un sous-arbre que s'il peut contenir
   des codes commençant par le préfixe, et le résultat sort trié. */
int compter_prefixe(const NoeudArbre *n, const char *prefixe, void (*traiter)(const Equipement *)) {
    int c, nb = 0;
    size_t lg = strlen(prefixe);
    if (n == NULL) return 0;
    c = strncmp(prefixe, n->equipement->code, lg);
    if (c <= 0) nb += compter_prefixe(n->gauche, prefixe, traiter);
    if (c == 0) { if (traiter) traiter(n->equipement); nb++; }
    if (c >= 0) nb += compter_prefixe(n->droite, prefixe, traiter);
    return nb;
}

static void liberer_noeuds(NoeudArbre *n) {
    if (n == NULL) return;
    liberer_noeuds(n->gauche);
    liberer_noeuds(n->droite);
    free(n);                     /* l'équipement appartient à la liste, on ne le libère pas */
}

void liberer_arbre(ArbreEquipements *a) { liberer_noeuds(a->racine); init_arbre(a); }

/* ======================================================================
   MODULE 2 : GESTION DES DEMANDES
   ====================================================================== */
void init_demandes(ListeDemandes *l) { l->tete = NULL; l->taille = 0; }

Demande *creer_demande(int id, int id_eq, const char *demandeur, const char *desc,
                       Priorite p, TypeMaintenance t) {
    Demande *d = malloc(sizeof *d);
    if (d == NULL) return NULL;
    d->id = id;
    d->id_equipement = id_eq;
    copier_chaine(d->demandeur, demandeur, sizeof d->demandeur);
    copier_chaine(d->description, desc, sizeof d->description);
    d->date_creation = date_maintenant();
    d->priorite = (p < BASSE || p > URGENTE) ? MOYENNE : p;
    d->type = t;
    d->statut = EN_ATTENTE;
    d->suivant = NULL;
    return d;
}

/* Ajout en fin de liste (ordre chronologique). */
int ajouter_demande(ListeDemandes *l, Demande *d) {
    Demande *p;
    if (d == NULL) return 0;
    d->suivant = NULL;
    if (l->tete == NULL) l->tete = d;
    else {
        for (p = l->tete; p->suivant != NULL; p = p->suivant) {}
        p->suivant = d;
    }
    l->taille++;
    return 1;
}

/* Vérifie l'équipement, l'ajoute à la liste, met à jour l'état de l'équipement
   (une panne signalée le passe EN_PANNE) puis insère la demande dans la file. */
int enregistrer_demande(Application *app, Demande *d) {
    Equipement *e;
    if (d == NULL) return 0;
    e = rechercher_equipement(&app->equipements, d->id_equipement);
    if (e == NULL || e->etat == HORS_SERVICE) return 0;
    if (!ajouter_demande(&app->demandes, d)) return 0;
    if (d->type == CORRECTIVE && e->etat == EN_SERVICE) changer_etat_equipement(e, EN_PANNE);
    enfiler(&app->file, d, calculer_niveau(d, e));
    return 1;
}

Demande *rechercher_demande(const ListeDemandes *l, int id) {
    Demande *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id == id) return p;
    return NULL;
}

/* Changer la priorité = retirer de la file puis réinsérer au bon rang. */
int modifier_priorite(Application *app, int id, Priorite p) {
    Demande *d = rechercher_demande(&app->demandes, id);
    if (d == NULL || p < BASSE || p > URGENTE) return 0;
    if (d->statut != EN_ATTENTE && d->statut != PLANIFIEE) return 0;
    d->priorite = p;
    retirer_de_file(&app->file, id);
    enfiler(&app->file, d, calculer_niveau(d, rechercher_equipement(&app->equipements, d->id_equipement)));
    return 1;
}

int annuler_demande(Application *app, int id) {
    Demande *d = rechercher_demande(&app->demandes, id);
    Equipement *e;
    if (d == NULL || (d->statut != EN_ATTENTE && d->statut != PLANIFIEE)) return 0;
    d->statut = ANNULEE;
    retirer_de_file(&app->file, id);
    /* plus aucune demande corrective ouverte : l'équipement repasse en service */
    e = rechercher_equipement(&app->equipements, d->id_equipement);
    if (e != NULL && e->etat == EN_PANNE && !demande_ouverte_pour(&app->demandes, e->id, CORRECTIVE))
        e->etat = EN_SERVICE;
    return 1;
}

/* 1 si une demande du type donné (-1 = tous) est encore ouverte pour l'équipement. */
int demande_ouverte_pour(const ListeDemandes *l, int id_eq, TypeMaintenance t) {
    const Demande *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id_equipement == id_eq && ((int)t < 0 || p->type == t)
            && p->statut != CLOTUREE && p->statut != ANNULEE) return 1;
    return 0;
}

void afficher_demande(const Demande *d) {
    char date[20];
    date_vers_texte(d->date_creation, date, sizeof date);
    printf("%4d | %4d | %-8s | %-10s | %-10s | %s | %-15s | %.40s\n", d->id, d->id_equipement,
           texte_priorite(d->priorite), texte_type(d->type), texte_statut(d->statut),
           date, d->demandeur, d->description);
}

void afficher_demandes(const ListeDemandes *l, int filtre_statut) {
    const Demande *p;
    int n = 0;
    printf("\n  ID | Équi | Priorité | Type       | Statut     | Date             | Demandeur       | Description\n");
    printf("-----+------+----------+------------+------------+------------------+-----------------+------------\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        if (filtre_statut < 0 || (int)p->statut == filtre_statut) { afficher_demande(p); n++; }
    printf("%d demande(s).\n", n);
}

void liberer_demandes(ListeDemandes *l) {
    Demande *p = l->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_demandes(l);
}

/* ======================================================================
   MODULE 3 : FILE DES INTERVENTIONS (files FIFO par priorité)
   ====================================================================== */
/* ================= File FIFO classique ================= */

void init_file_fifo(File *f) { f->tete = f->queue = NULL; f->taille = 0; }

int enfiler_fifo(File *f, Demande *d) {
    NoeudFile *n = malloc(sizeof *n);
    if (n == NULL || d == NULL) { free(n); return 0; }
    n->demande = d;
    n->suivant = NULL;
    if (f->queue == NULL) f->tete = n;      /* file vide */
    else f->queue->suivant = n;
    f->queue = n;
    f->taille++;
    return 1;
}

Demande *defiler_fifo(File *f) {
    NoeudFile *n = f->tete;
    Demande *d;
    if (n == NULL) return NULL;
    d = n->demande;
    f->tete = n->suivant;
    if (f->tete == NULL) f->queue = NULL;   /* la file redevient vide */
    free(n);
    f->taille--;
    return d;
}

int file_fifo_vide(const File *f) { return f->tete == NULL; }

/* Retrait au milieu (annulation, changement de priorité) : on met à jour la queue si besoin. */
int retirer_fifo(File *f, int id_demande) {
    NoeudFile *p = f->tete, *prec = NULL;
    while (p != NULL && p->demande->id != id_demande) { prec = p; p = p->suivant; }
    if (p == NULL) return 0;
    if (prec == NULL) f->tete = p->suivant; else prec->suivant = p->suivant;
    if (f->queue == p) f->queue = prec;
    free(p);
    f->taille--;
    return 1;
}

/* ================= File de priorité ================= */

/* niveaux[0] = URGENTE, niveaux[3] = BASSE */
static int indice(Priorite p) { return URGENTE - p; }

void init_file(FilePriorite *f) {
    int i;
    for (i = 0; i < NB_NIVEAUX; i++) init_file_fifo(&f->niveaux[i]);
    f->taille = 0;
}

/* Niveau effectif : la priorité saisie, relevée d'un cran pour un équipement critique (criticité 3). */
Priorite calculer_niveau(const Demande *d, const Equipement *e) {
    int n = d->priorite;
    if (e != NULL && e->criticite == 3 && n < URGENTE) n++;
    return (Priorite)n;
}

int enfiler(FilePriorite *f, Demande *d, Priorite niveau) {
    if (niveau < BASSE || niveau > URGENTE) niveau = MOYENNE;
    if (!enfiler_fifo(&f->niveaux[indice(niveau)], d)) return 0;
    f->taille++;
    return 1;
}

/* On sert la première file non vide en partant du niveau le plus haut. */
Demande *defiler(FilePriorite *f) {
    int i;
    for (i = 0; i < NB_NIVEAUX; i++)
        if (!file_fifo_vide(&f->niveaux[i])) { f->taille--; return defiler_fifo(&f->niveaux[i]); }
    return NULL;
}

Demande *consulter_tete(const FilePriorite *f) {
    int i;
    for (i = 0; i < NB_NIVEAUX; i++)
        if (!file_fifo_vide(&f->niveaux[i])) return f->niveaux[i].tete->demande;
    return NULL;
}

int retirer_de_file(FilePriorite *f, int id_demande) {
    int i;
    for (i = 0; i < NB_NIVEAUX; i++)
        if (retirer_fifo(&f->niveaux[i], id_demande)) { f->taille--; return 1; }
    return 0;
}

int est_vide(const FilePriorite *f) { return f->taille == 0; }

void afficher_file(const FilePriorite *f, const ListeEquipements *eq) {
    const NoeudFile *p;
    Date now = date_maintenant();
    int i, rang = 1;
    if (est_vide(f)) { printf("\nLa file des interventions est vide.\n"); return; }
    printf("\nRang | Niveau   | Demande | Saisie   | Équipement             | Attente | Description\n");
    printf("-----+----------+---------+----------+------------------------+---------+------------\n");
    for (i = 0; i < NB_NIVEAUX; i++)
        for (p = f->niveaux[i].tete; p != NULL; p = p->suivant, rang++) {
            const Demande *d = p->demande;
            const Equipement *e = rechercher_equipement(eq, d->id_equipement);
            printf("%4d | %-8s | %7d | %-8s | %-22s | %5.1f h | %.40s\n", rang,
                   texte_priorite((Priorite)(URGENTE - i)), d->id, texte_priorite(d->priorite),
                   e ? e->nom : "(supprimé)", diff_minutes(d->date_creation, now) / 60.0, d->description);
        }
}

/* Au chargement : les demandes EN_ATTENTE ou PLANIFIEE sont remises en file, dans l'ordre
   de la liste (chronologique), donc l'ordre d'arrivée est conservé dans chaque niveau. */
void reconstruire_file(Application *app) {
    Demande *d;
    liberer_file(&app->file);
    for (d = app->demandes.tete; d != NULL; d = d->suivant)
        if (d->statut == EN_ATTENTE || d->statut == PLANIFIEE)
            enfiler(&app->file, d, calculer_niveau(d, rechercher_equipement(&app->equipements, d->id_equipement)));
}

/* Libère seulement les noeuds : les demandes appartiennent à ListeDemandes. */
void liberer_file(FilePriorite *f) {
    while (!est_vide(f)) defiler(f);
}

/* ======================================================================
   MODULE 4 : OPÉRATIONS DE MAINTENANCE
   ====================================================================== */
void init_operations(ListeOperations *l) { l->tete = NULL; l->taille = 0; }

/* Prend la demande la plus prioritaire, l'affecte au technicien et ouvre l'opération.
   Renvoie NULL (et ne touche pas la file) si la file est vide ou le technicien indisponible. */
Operation *demarrer_operation(Application *app, int id_technicien) {
    Technicien *t = rechercher_technicien(&app->techniciens, id_technicien);
    Demande *d;
    Equipement *e;
    Operation *op;
    if (t == NULL || t->dispo != DISPONIBLE || est_vide(&app->file)) return NULL;
    op = malloc(sizeof *op);
    if (op == NULL) return NULL;
    d = defiler(&app->file);
    e = rechercher_equipement(&app->equipements, d->id_equipement);

    op->id = app->ids.operation++;
    op->id_demande = d->id;
    op->id_equipement = d->id_equipement;
    op->id_technicien = id_technicien;
    op->debut = date_maintenant();
    op->fin = op->debut;
    op->cloturee = 0;
    op->duree_min = 0;
    op->travaux[0] = '\0';
    op->cout_main_oeuvre = 0.0f;
    op->cout_pieces = 0.0f;
    op->resultat = REPARE;
    op->suivant = NULL;

    d->statut = EN_COURS;
    if (e != NULL) changer_etat_equipement(e, EN_MAINTENANCE);
    changer_dispo(t, OCCUPE);
    archiver_operation(&app->historique, op);   /* visible tout de suite dans l'historique */
    return op;
}

/* Sort les pièces du stock et ajoute leur coût à l'opération. */
int ajouter_piece_operation(Application *app, Operation *op, int id_piece, int qte) {
    float cout;
    if (op == NULL || op->cloturee || qte <= 0) return 0;
    if (!sortie_stock(&app->stock, id_piece, qte, &cout)) return 0;
    op->cout_pieces += cout;
    enregistrer_mouvement(&app->mouvements, id_piece, op->id, -qte);
    return 1;
}

/* Clôture : durée (saisie, ou calculée si duree_min <= 0), coûts, statuts, technicien libéré. */
int cloturer_operation(Application *app, int id_op, const char *travaux, Resultat r, int duree_min) {
    Operation *op = rechercher_operation(&app->historique, id_op);
    Demande *d;
    Equipement *e;
    Technicien *t;
    if (op == NULL || op->cloturee) return 0;

    op->fin = date_maintenant();
    op->duree_min = duree_min > 0 ? duree_min : diff_minutes(op->debut, op->fin);
    if (op->duree_min < 1) op->duree_min = 1;
    copier_chaine(op->travaux, travaux, sizeof op->travaux);
    op->resultat = r;
    op->cout_main_oeuvre = op->duree_min / 60.0f * TAUX_HORAIRE;
    op->cloturee = 1;

    d = rechercher_demande(&app->demandes, op->id_demande);
    if (d != NULL) d->statut = CLOTUREE;

    e = rechercher_equipement(&app->equipements, op->id_equipement);
    if (e != NULL) {
        if (r == NON_REPARABLE) e->etat = HORS_SERVICE;
        else if (demande_ouverte_pour(&app->demandes, e->id, CORRECTIVE)) e->etat = EN_PANNE;
        else e->etat = EN_SERVICE;
    }

    t = rechercher_technicien(&app->techniciens, op->id_technicien);
    if (t != NULL) {
        t->nb_interventions++;
        t->minutes_travaillees += op->duree_min;
        changer_dispo(t, DISPONIBLE);
    }
    return 1;
}

Operation *rechercher_operation(const ListeOperations *l, int id) {
    Operation *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id == id) return p;
    return NULL;
}

void afficher_operation(const Operation *op) {
    char deb[20];
    date_vers_texte(op->debut, deb, sizeof deb);
    printf("%4d | %4d | %4d | %4d | %s | %5d | %-20s | %8.2f | %.35s\n", op->id, op->id_demande,
           op->id_equipement, op->id_technicien, deb, op->duree_min,
           op->cloturee ? texte_resultat(op->resultat) : "EN COURS",
           op->cout_main_oeuvre + op->cout_pieces, op->travaux);
}

void afficher_operations_en_cours(const ListeOperations *l) {
    const Operation *p;
    int n = 0;
    printf("\n  Op | Dem  | Équi | Tech | Début            | Durée | Résultat             | Coût     | Travaux\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        if (!p->cloturee) { afficher_operation(p); n++; }
    printf("%d opération(s) en cours.\n", n);
}

void liberer_operations(ListeOperations *l) {
    Operation *p = l->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_operations(l);
}

/* ======================================================================
   MODULE 5 : HISTORIQUE ET STATISTIQUES
   ====================================================================== */
/* Ajout en tête : les opérations les plus récentes apparaissent en premier. */
int archiver_operation(ListeOperations *h, Operation *op) {
    if (op == NULL) return 0;
    op->suivant = h->tete;
    h->tete = op;
    h->taille++;
    return 1;
}

void historique_equipement(const ListeOperations *h, int id_eq) {
    const Operation *p;
    int n = 0;
    float total = 0.0f;
    printf("\n  Op | Dem  | Équi | Tech | Début            | Durée | Résultat             | Coût     | Travaux\n");
    for (p = h->tete; p != NULL; p = p->suivant)
        if (p->id_equipement == id_eq) {
            afficher_operation(p);
            n++;
            total += p->cout_main_oeuvre + p->cout_pieces;
        }
    printf("%d intervention(s), coût total %.2f DT, MTTR %.1f min.\n", n, total, calculer_mttr(h, id_eq));
}

void historique_periode(const ListeOperations *h, Date du, Date au) {
    const Operation *p;
    int n = 0;
    printf("\n  Op | Dem  | Équi | Tech | Début            | Durée | Résultat             | Coût     | Travaux\n");
    for (p = h->tete; p != NULL; p = p->suivant)
        if (comparer_dates(p->debut, du) >= 0 && comparer_dates(p->debut, au) <= 0) {
            afficher_operation(p);
            n++;
        }
    printf("%d intervention(s) sur la période.\n", n);
}

/* Temps moyen de réparation des opérations clôturées (id_eq = -1 : tout le parc). */
float calculer_mttr(const ListeOperations *h, int id_eq) {
    const Operation *p;
    long somme = 0;
    int n = 0;
    for (p = h->tete; p != NULL; p = p->suivant)
        if (p->cloturee && (id_eq < 0 || p->id_equipement == id_eq)) { somme += p->duree_min; n++; }
    return n > 0 ? (float)somme / n : 0.0f;
}

/* Un seul parcours de chaque liste. */
Statistiques calculer_statistiques(const Application *app) {
    Statistiques s = {0};
    const Equipement *e;
    const Demande *d;
    const Operation *o;
    for (e = app->equipements.tete; e != NULL; e = e->suivant) {
        s.nb_equipements++;
        s.par_etat[e->etat]++;
    }
    for (d = app->demandes.tete; d != NULL; d = d->suivant) {
        s.par_priorite[d->priorite]++;
        if (d->statut != CLOTUREE && d->statut != ANNULEE) s.nb_demandes_ouvertes++;
    }
    for (o = app->historique.tete; o != NULL; o = o->suivant) {
        s.nb_operations++;
        s.cout_total += o->cout_main_oeuvre + o->cout_pieces;
    }
    s.mttr_min = calculer_mttr(&app->historique, -1);
    s.taux_disponibilite = s.nb_equipements > 0 ? 100.0f * s.par_etat[EN_SERVICE] / s.nb_equipements : 0.0f;
    return s;
}

static int cmp_pannes(const void *a, const void *b) {
    const Equipement *ea = *(const Equipement * const *)a;
    const Equipement *eb = *(const Equipement * const *)b;
    return eb->nb_pannes - ea->nb_pannes;
}

/* Copie des pointeurs dans un tableau, tri par qsort : la liste n'est pas modifiée. */
void top_equipements_pannes(const ListeEquipements *l, int n) {
    const Equipement **tab;
    const Equipement *p;
    int i = 0;
    if (l->taille == 0) { printf("Aucun équipement.\n"); return; }
    tab = malloc(l->taille * sizeof *tab);
    if (tab == NULL) return;
    for (p = l->tete; p != NULL; p = p->suivant) tab[i++] = p;
    qsort(tab, l->taille, sizeof *tab, cmp_pannes);
    printf("\nTop %d des équipements les plus souvent en panne :\n", n);
    for (i = 0; i < n && i < l->taille; i++)
        printf("  %d. %-22s (%s) : %d panne(s)\n", i + 1, tab[i]->nom, tab[i]->code, tab[i]->nb_pannes);
    free(tab);
}

static void barre(const char *label, int v, int max) {
    int i, l = max > 0 ? v * 30 / max : 0;
    printf("  %-14s %3d ", label, v);
    for (i = 0; i < l; i++) putchar('#');
    putchar('\n');
}

void afficher_statistiques(const Statistiques *s) {
    int i, max = 0;
    printf("\n===== TABLEAU DE BORD =====\n");
    printf("Équipements           : %d\n", s->nb_equipements);
    for (i = EN_SERVICE; i <= HORS_SERVICE; i++)
        printf("  %-20s: %d\n", texte_etat((EtatEquipement)i), s->par_etat[i]);
    printf("Taux de disponibilité : %.1f %%\n", s->taux_disponibilite);
    printf("Demandes ouvertes     : %d\n", s->nb_demandes_ouvertes);
    printf("Opérations            : %d\n", s->nb_operations);
    printf("MTTR                  : %.1f min\n", s->mttr_min);
    printf("Coût total            : %.2f DT\n", s->cout_total);
    printf("Demandes par priorité :\n");
    for (i = BASSE; i <= URGENTE; i++) if (s->par_priorite[i] > max) max = s->par_priorite[i];
    for (i = BASSE; i <= URGENTE; i++) barre(texte_priorite((Priorite)i), s->par_priorite[i], max);
}

/* Rapport CSV : une ligne par équipement avec ses indicateurs. */
int exporter_rapport(const Application *app, const char *fichier) {
    FILE *f = fopen(fichier, "w");
    const Equipement *e;
    const Operation *o;
    if (f == NULL) return 0;
    fprintf(f, "id;code;nom;etat;nb_pannes;nb_interventions;mttr_min;cout_total\n");
    for (e = app->equipements.tete; e != NULL; e = e->suivant) {
        int n = 0;
        float cout = 0.0f;
        for (o = app->historique.tete; o != NULL; o = o->suivant)
            if (o->id_equipement == e->id) { n++; cout += o->cout_main_oeuvre + o->cout_pieces; }
        fprintf(f, "%d;%s;%s;%s;%d;%d;%.1f;%.2f\n", e->id, e->code, e->nom, texte_etat(e->etat),
                e->nb_pannes, n, calculer_mttr(&app->historique, e->id), cout);
    }
    fclose(f);
    return 1;
}

/* ======================================================================
   MODULE COMPLÉMENTAIRE A : TECHNICIENS ET AFFECTATION
   ====================================================================== */
void init_techniciens(ListeTechniciens *l) { l->tete = NULL; l->taille = 0; }

Technicien *creer_technicien(int id, const char *nom, const char *prenom, const char *specialite) {
    Technicien *t = malloc(sizeof *t);
    if (t == NULL) return NULL;
    t->id = id;
    copier_chaine(t->nom, nom, sizeof t->nom);
    copier_chaine(t->prenom, prenom, sizeof t->prenom);
    copier_chaine(t->specialite, specialite, sizeof t->specialite);
    t->dispo = DISPONIBLE;
    t->nb_interventions = 0;
    t->minutes_travaillees = 0;
    t->suivant = NULL;
    return t;
}

int ajouter_technicien(ListeTechniciens *l, Technicien *t) {
    Technicien *p;
    if (t == NULL || rechercher_technicien(l, t->id) != NULL) return 0;
    t->suivant = NULL;
    if (l->tete == NULL) l->tete = t;
    else {
        for (p = l->tete; p->suivant != NULL; p = p->suivant) {}
        p->suivant = t;
    }
    l->taille++;
    return 1;
}

Technicien *rechercher_technicien(const ListeTechniciens *l, int id) {
    Technicien *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id == id) return p;
    return NULL;
}

int modifier_technicien(Technicien *t, const char *specialite) {
    if (t == NULL || specialite == NULL || specialite[0] == '\0') return 0;
    copier_chaine(t->specialite, specialite, sizeof t->specialite);
    return 1;
}

int changer_dispo(Technicien *t, DispoTechnicien d) {
    if (t == NULL || d < DISPONIBLE || d > ABSENT) return 0;
    t->dispo = d;
    return 1;
}

/* Retire le technicien de la liste sans le libérer (il part dans la pile d'annulation).
   Un technicien occupé ne peut pas être retiré (une opération est en cours). */
Technicien *retirer_technicien(ListeTechniciens *l, int id) {
    Technicien *p = l->tete, *prec = NULL;
    while (p != NULL && p->id != id) { prec = p; p = p->suivant; }
    if (p == NULL || p->dispo == OCCUPE) return NULL;
    if (prec == NULL) l->tete = p->suivant; else prec->suivant = p->suivant;
    p->suivant = NULL;
    l->taille--;
    return p;
}

/* Un seul parcours : parmi les techniciens disponibles dont la spécialité correspond
   à la catégorie de l'équipement, garde celui qui a le moins travaillé.
   Si aucun spécialiste n'est libre, propose le généraliste le moins chargé ("polyvalent").
   NULL si personne n'est disponible : la demande reste dans la file. */
Technicien *proposer_technicien(const ListeTechniciens *l, const Equipement *e) {
    Technicien *p, *meilleur = NULL, *poly = NULL;
    for (p = l->tete; p != NULL; p = p->suivant) {
        if (p->dispo != DISPONIBLE) continue;
        if (e != NULL && strcasecmp(p->specialite, e->categorie) == 0) {
            if (meilleur == NULL || p->minutes_travaillees < meilleur->minutes_travaillees) meilleur = p;
        } else if (strcasecmp(p->specialite, "polyvalent") == 0) {
            if (poly == NULL || p->minutes_travaillees < poly->minutes_travaillees) poly = p;
        }
    }
    return meilleur != NULL ? meilleur : poly;
}

void afficher_techniciens(const ListeTechniciens *l) {
    const Technicien *p;
    printf("\n  ID | Nom                  | Prénom          | Spécialité     | Dispo\n");
    printf("-----+----------------------+-----------------+----------------+-----------\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        printf("%4d | %-20s | %-15s | %-14s | %s\n", p->id, p->nom, p->prenom, p->specialite, texte_dispo(p->dispo));
    printf("%d technicien(s).\n", l->taille);
}

void afficher_charge(const ListeTechniciens *l) {
    const Technicien *p;
    printf("\n  ID | Technicien                 | Interv. | Heures | Durée moy.\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        printf("%4d | %-12s %-13s | %7d | %6.1f | %6.1f min\n", p->id, p->prenom, p->nom,
               p->nb_interventions, p->minutes_travaillees / 60.0,
               p->nb_interventions ? (double)p->minutes_travaillees / p->nb_interventions : 0.0);
}

void liberer_techniciens(ListeTechniciens *l) {
    Technicien *p = l->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_techniciens(l);
}

/* ======================================================================
   MODULE COMPLÉMENTAIRE B : STOCK DE PIÈCES
   ====================================================================== */
void init_stock(ListePieces *l) { l->tete = NULL; l->taille = 0; }

Piece *creer_piece(int id, const char *ref, const char *designation, int qte, int seuil, float prix) {
    Piece *p = malloc(sizeof *p);
    if (p == NULL) return NULL;
    p->id = id;
    copier_chaine(p->reference, ref, sizeof p->reference);
    copier_chaine(p->designation, designation, sizeof p->designation);
    p->quantite = qte < 0 ? 0 : qte;
    p->seuil_alerte = seuil < 0 ? 0 : seuil;
    p->prix_unitaire = prix < 0 ? 0 : prix;
    p->suivant = NULL;
    return p;
}

/* Référence unique vérifiée à l'insertion. */
int ajouter_piece(ListePieces *l, Piece *p) {
    Piece *q, *dernier = NULL;
    if (p == NULL) return 0;
    for (q = l->tete; q != NULL; q = q->suivant) {
        if (strcmp(q->reference, p->reference) == 0 || q->id == p->id) return 0;
        dernier = q;
    }
    p->suivant = NULL;
    if (dernier == NULL) l->tete = p; else dernier->suivant = p;
    l->taille++;
    return 1;
}

Piece *rechercher_piece(const ListePieces *l, int id) {
    Piece *p;
    for (p = l->tete; p != NULL; p = p->suivant)
        if (p->id == id) return p;
    return NULL;
}

/* Retire la pièce du catalogue sans la libérer (elle part dans la pile d'annulation). */
Piece *retirer_piece(ListePieces *l, int id) {
    Piece *p = l->tete, *prec = NULL;
    while (p != NULL && p->id != id) { prec = p; p = p->suivant; }
    if (p == NULL) return NULL;
    if (prec == NULL) l->tete = p->suivant; else prec->suivant = p->suivant;
    p->suivant = NULL;
    l->taille--;
    return p;
}

int entree_stock(ListePieces *l, int id_piece, int qte) {
    Piece *p = rechercher_piece(l, id_piece);
    if (p == NULL || qte <= 0) return 0;
    p->quantite += qte;
    return 1;
}

/* Seul point de contrôle des sorties : refuse si le stock est insuffisant. */
int sortie_stock(ListePieces *l, int id_piece, int qte, float *cout) {
    Piece *p = rechercher_piece(l, id_piece);
    if (p == NULL || qte <= 0 || p->quantite < qte) return 0;
    p->quantite -= qte;
    if (cout != NULL) *cout = qte * p->prix_unitaire;
    return 1;
}

int est_sous_seuil(const Piece *p) { return p->quantite <= p->seuil_alerte; }

int nb_pieces_sous_seuil(const ListePieces *l) {
    const Piece *p;
    int n = 0;
    for (p = l->tete; p != NULL; p = p->suivant) if (est_sous_seuil(p)) n++;
    return n;
}

/* Quantité conseillée : remonter au double du seuil. */
void pieces_a_commander(const ListePieces *l) {
    const Piece *p;
    int n = 0;
    printf("\nPièces à commander :\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        if (est_sous_seuil(p)) {
            int conseil = 2 * p->seuil_alerte - p->quantite;
            printf("  %-12s %-30s stock %3d / seuil %3d -> commander %d\n",
                   p->reference, p->designation, p->quantite, p->seuil_alerte, conseil > 1 ? conseil : 1);
            n++;
        }
    if (n == 0) printf("  Aucune, tous les stocks sont au-dessus du seuil.\n");
}

void afficher_stock(const ListePieces *l) {
    const Piece *p;
    printf("\n  ID | Référence    | Désignation                    | Qté | Seuil | Prix (DT)\n");
    printf("-----+--------------+--------------------------------+-----+-------+----------\n");
    for (p = l->tete; p != NULL; p = p->suivant)
        printf("%4d | %-12s | %-30s | %3d | %5d | %8.2f%s\n", p->id, p->reference, p->designation,
               p->quantite, p->seuil_alerte, p->prix_unitaire, est_sous_seuil(p) ? "  ALERTE" : "");
}

/* Trace de chaque sortie (ajout en tête). */
int enregistrer_mouvement(ListeMouvements *m, int id_piece, int id_op, int qte) {
    Mouvement *mv = malloc(sizeof *mv);
    if (mv == NULL) return 0;
    mv->id_piece = id_piece;
    mv->id_operation = id_op;
    mv->quantite = qte;
    mv->date = date_maintenant();
    mv->suivant = m->tete;
    m->tete = mv;
    m->taille++;
    return 1;
}

void afficher_mouvements(const ListeMouvements *m, int id_piece) {
    const Mouvement *p;
    char d[20];
    printf("\nPièce | Opération | Quantité | Date\n");
    for (p = m->tete; p != NULL; p = p->suivant)
        if (id_piece < 0 || p->id_piece == id_piece) {
            date_vers_texte(p->date, d, sizeof d);
            printf("%5d | %9d | %8d | %s\n", p->id_piece, p->id_operation, p->quantite, d);
        }
}

void liberer_stock(ListePieces *l) {
    Piece *p = l->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_stock(l);
}

void liberer_mouvements(ListeMouvements *m) {
    Mouvement *p = m->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    m->tete = NULL; m->taille = 0;
}

/* ======================================================================
   MODULE COMPLÉMENTAIRE C : MAINTENANCE PRÉVENTIVE
   ====================================================================== */
void init_plans(ListePlans *l) { l->tete = NULL; l->taille = 0; }

Plan *creer_plan(int id, int id_eq, const char *tache, int periodicite, Date premiere) {
    Plan *p = malloc(sizeof *p);
    if (p == NULL) return NULL;
    p->id = id;
    p->id_equipement = id_eq;
    copier_chaine(p->tache, tache, sizeof p->tache);
    p->periodicite_jours = periodicite < 1 ? 1 : periodicite;
    p->prochaine_echeance = premiere;
    p->suivant = NULL;
    return p;
}

/* Insertion triée par date d'échéance : l'échéancier s'affiche directement dans l'ordre. */
int ajouter_plan(ListePlans *l, Plan *p) {
    Plan *q;
    if (p == NULL) return 0;
    if (l->tete == NULL || comparer_dates(p->prochaine_echeance, l->tete->prochaine_echeance) < 0) {
        p->suivant = l->tete;
        l->tete = p;
    } else {
        q = l->tete;
        while (q->suivant != NULL && comparer_dates(q->suivant->prochaine_echeance, p->prochaine_echeance) <= 0)
            q = q->suivant;
        p->suivant = q->suivant;
        q->suivant = p;
    }
    l->taille++;
    return 1;
}

/* Retire le plan de la liste sans le libérer (utile pour le réinsérer). */
static Plan *detacher_plan(ListePlans *l, int id) {
    Plan *p = l->tete, *prec = NULL;
    while (p != NULL && p->id != id) { prec = p; p = p->suivant; }
    if (p == NULL) return NULL;
    if (prec == NULL) l->tete = p->suivant; else prec->suivant = p->suivant;
    p->suivant = NULL;
    l->taille--;
    return p;
}

int supprimer_plan(ListePlans *l, int id) {
    Plan *p = detacher_plan(l, id);
    if (p == NULL) return 0;
    free(p);
    return 1;
}

/* Pour chaque plan échu : crée une demande PREVENTIVE de priorité MOYENNE (sauf si une
   demande préventive est déjà ouverte pour l'équipement), puis repousse l'échéance.
   Renvoie le nombre de demandes créées. */
int generer_demandes_echues(Application *app) {
    Date now = date_maintenant();
    Plan *p, *reinserer = NULL, *s;
    int n = 0;
    while (app->plans.tete != NULL && comparer_dates(app->plans.tete->prochaine_echeance, now) <= 0) {
        p = detacher_plan(&app->plans, app->plans.tete->id);   /* liste triée : les échus sont en tête */
        if (!demande_ouverte_pour(&app->demandes, p->id_equipement, PREVENTIVE)) {
            Demande *d = creer_demande(app->ids.demande, p->id_equipement, "Plan préventif",
                                       p->tache, MOYENNE, PREVENTIVE);
            if (d != NULL && enregistrer_demande(app, d)) { app->ids.demande++; n++; }
            else free(d);
        }
        while (comparer_dates(p->prochaine_echeance, now) <= 0)
            p->prochaine_echeance = ajouter_jours(p->prochaine_echeance, p->periodicite_jours);
        p->suivant = reinserer;          /* mis de côté pour ne pas le retraiter */
        reinserer = p;
    }
    for (p = reinserer; p != NULL; p = s) { s = p->suivant; ajouter_plan(&app->plans, p); }
    return n;
}

void afficher_echeancier(const ListePlans *l, const ListeEquipements *eq, int jours) {
    const Plan *p;
    Date limite = ajouter_jours(date_maintenant(), jours);
    char d[20];
    printf("\nÉchéances des %d prochains jours :\n", jours);
    printf("Plan | Échéance         | Équipement             | Tous les | Tâche\n");
    for (p = l->tete; p != NULL && comparer_dates(p->prochaine_echeance, limite) <= 0; p = p->suivant) {
        const Equipement *e = rechercher_equipement(eq, p->id_equipement);
        date_vers_texte(p->prochaine_echeance, d, sizeof d);
        printf("%4d | %s | %-22s | %4d j  | %s\n", p->id, d, e ? e->nom : "(supprimé)", p->periodicite_jours, p->tache);
    }
}

void liberer_plans(ListePlans *l) {
    Plan *p = l->tete, *s;
    while (p != NULL) { s = p->suivant; free(p); p = s; }
    init_plans(l);
}

/* ======================================================================
   PILE D'ANNULATION DES SUPPRESSIONS
   ====================================================================== */
void init_pile(Pile *p) { p->sommet = NULL; p->taille = 0; }

int empiler(Pile *p, TypeAction type, void *donnee) {
    ElementPile *e = malloc(sizeof *e);
    if (e == NULL || donnee == NULL) { free(e); return 0; }
    e->type = type;
    e->donnee = donnee;
    e->suivant = p->sommet;     /* le nouvel élément devient le sommet */
    p->sommet = e;
    p->taille++;
    return 1;
}

int depiler(Pile *p, TypeAction *type, void **donnee) {
    ElementPile *e = p->sommet;
    if (e == NULL) return 0;
    *type = e->type;
    *donnee = e->donnee;
    p->sommet = e->suivant;
    free(e);
    p->taille--;
    return 1;
}

const ElementPile *sommet_pile(const Pile *p) { return p->sommet; }

int pile_vide(const Pile *p) { return p->sommet == NULL; }

static void decrire(const ElementPile *e) {
    switch (e->type) {
    case SUPPR_EQUIPEMENT: {
        const Equipement *q = e->donnee;
        printf("équipement %d (%s - %s)", q->id, q->code, q->nom); break; }
    case SUPPR_TECHNICIEN: {
        const Technicien *t = e->donnee;
        printf("technicien %d (%s %s)", t->id, t->prenom, t->nom); break; }
    case SUPPR_PIECE: {
        const Piece *pc = e->donnee;
        printf("pièce %d (%s)", pc->id, pc->reference); break; }
    }
}

void afficher_pile(const Pile *p) {
    const ElementPile *e;
    int i = 1;
    if (pile_vide(p)) { printf("\nAucune suppression à annuler.\n"); return; }
    printf("\nSuppressions annulables (la plus récente en premier) :\n");
    for (e = p->sommet; e != NULL; e = e->suivant, i++) { printf("  %d. ", i); decrire(e); printf("\n"); }
}

void liberer_pile(Pile *p) {
    TypeAction t;
    void *d;
    while (depiler(p, &t, &d)) free(d);    /* les éléments retirés n'appartiennent plus à aucune liste */
}

/* Dépile la dernière suppression et remet l'élément dans sa liste (et dans l'arbre pour un
   équipement). Si la réinsertion échoue (ex. code réutilisé entre-temps), l'élément est libéré.
   Renvoie 1 si restauré, 0 si pile vide ou échec. */
int annuler_derniere_suppression(Application *app) {
    TypeAction type;
    void *d;
    int ok = 0;
    if (!depiler(&app->annulations, &type, &d)) return 0;
    switch (type) {
    case SUPPR_EQUIPEMENT: ok = ajouter_equipement(&app->equipements, &app->index_equipements, d); break;
    case SUPPR_TECHNICIEN: ok = ajouter_technicien(&app->techniciens, d); break;
    case SUPPR_PIECE:      ok = ajouter_piece(&app->stock, d); break;
    }
    if (!ok) free(d);
    return ok;
}

/* ======================================================================
   PERSISTANCE (FICHIERS)
   ====================================================================== */
#define MAX_LIGNE  512
#define MAX_CHAMPS 16

void init_application(Application *app) {
    init_equipements(&app->equipements);
    init_arbre(&app->index_equipements);
    init_pile(&app->annulations);
    init_demandes(&app->demandes);
    init_file(&app->file);
    init_operations(&app->historique);
    init_techniciens(&app->techniciens);
    init_sto