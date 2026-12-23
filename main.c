/*
 * =====================================================================
 *   EQUIPMENT BORROWING SYSTEM  (console application, plain C)
 * =====================================================================
 *  Data files (created automatically, pipe-separated text):
 *     equipment.txt, students.txt, transactions.txt
 *     admin.dat          -> administrator login (password is salted + hashed)
 *     audit.log          -> who did what and when
 *     backups/           -> one copy of every data file per day
 *     barcode_print.html -> printable barcode label sheet (made on demand)
 *
 *  Rules you can change below (see "SETTINGS"):
 *     LOAN_DAYS, MAX_ITEMS_PER_STUDENT, MIN_PASSWORD_LENGTH
 *
 *  Build (Windows / MinGW or Linux / macOS):
 *     gcc equipment_system.c -o equipment_system
 * =====================================================================
 */

#ifndef _WIN32
    #define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <stdint.h>
#include <stdarg.h>

#ifdef _WIN32
    #include <windows.h>
    #include <shellapi.h>
    #include <winspool.h>
    #include <conio.h>
    #include <direct.h>
    #include <io.h>
    #define access _access
    #define F_OK 0
    #define makeDirectory(path) _mkdir(path)
#else
    #include <sys/stat.h>
    #include <unistd.h>
    #include <termios.h>
    #define makeDirectory(path) mkdir((path), 0755)
#endif

/* =========================================
                 SETTINGS
========================================= */

#define LOAN_DAYS              3    /* days a student may keep an item     */
#define MAX_ITEMS_PER_STUDENT  3    /* items one student may hold at once  */
#define MIN_PASSWORD_LENGTH    6
#define MAX_LOGIN_ATTEMPTS     3
#define PASSWORD_ROUNDS        20000
#define AUDIT_VIEW_LINES       30

#define TEXT_SIZE 150
#define LINE_SIZE 1024

#define EQUIPMENT_FILE   "equipment.txt"
#define STUDENT_FILE     "students.txt"
#define TRANSACTION_FILE "transactions.txt"
#define ADMIN_FILE       "admin.dat"
#define AUDIT_FILE       "audit.log"
#define LOCK_FILE        "system.lock"
#define BACKUP_FOLDER    "backups"
#define HTML_FILE        "barcode_print.html"
#define BARCODE_FOLDER   "barcodes"

/* =========================================
              DATA STRUCTURES
========================================= */

typedef struct {
    char id[20];
    char name[TEXT_SIZE];
    char location[TEXT_SIZE];
    char condition[30];      /* Functional | Damaged                          */
    char availability[30];   /* Available | Borrowed | Under Maintenance | Lost */
    char dateRegistered[30];
    char borrowedBy[30];     /* student number, or "-"                        */
} Equipment;

typedef struct {
    char studentNo[30];
    char name[TEXT_SIZE];
    char program[TEXT_SIZE];
    char yearLevel[30];
    int age;
    char gender[20];
} Student;

typedef struct {
    char transactionID[30];
    char studentNo[30];
    char equipmentID[20];
    char borrowedAt[30];
    char dueAt[30];          /* MM/DD/YYYY                                    */
    char returnedAt[30];
    char returnCondition[30];
    char status[20];         /* Borrowed | Returned | Lost                    */
    char remarks[TEXT_SIZE];
} Transaction;

/* Records live in dynamic arrays, so there is no fixed record limit. */
Equipment   *equipment    = NULL;
Student     *students     = NULL;
Transaction *transactions = NULL;

int equipmentCount = 0,   equipmentCapacity = 0;
int studentCount = 0,     studentCapacity = 0;
int transactionCount = 0, transactionCapacity = 0;

char currentAdmin[80] = "";
int inputClosed = 0;
int lockHeld = 0;

/* =========================================
            MEMORY (GROWING ARRAYS)
========================================= */

int reserveEquipment(int needed) {
    if (needed <= equipmentCapacity) return 1;
    int capacity = equipmentCapacity ? equipmentCapacity : 64;
    while (capacity < needed) capacity *= 2;
    Equipment *p = realloc(equipment, (size_t)capacity * sizeof(Equipment));
    if (p == NULL) return 0;
    equipment = p;
    equipmentCapacity = capacity;
    return 1;
}

int reserveStudents(int needed) {
    if (needed <= studentCapacity) return 1;
    int capacity = studentCapacity ? studentCapacity : 64;
    while (capacity < needed) capacity *= 2;
    Student *p = realloc(students, (size_t)capacity * sizeof(Student));
    if (p == NULL) return 0;
    students = p;
    studentCapacity = capacity;
    return 1;
}

int reserveTransactions(int needed) {
    if (needed <= transactionCapacity) return 1;
    int capacity = transactionCapacity ? transactionCapacity : 128;
    while (capacity < needed) capacity *= 2;
    Transaction *p = realloc(transactions, (size_t)capacity * sizeof(Transaction));
    if (p == NULL) return 0;
    transactions = p;
    transactionCapacity = capacity;
    return 1;
}

/* =========================================
              GENERAL FUNCTIONS
========================================= */

void trimNewline(char *str) {
    str[strcspn(str, "\r\n")] = '\0';
}

void trimSpaces(char *str) {
    size_t len = strlen(str);
    while (len > 0 && isspace((unsigned char)str[len - 1])) {
        str[--len] = '\0';
    }
    size_t start = 0;
    while (str[start] && isspace((unsigned char)str[start])) start++;
    if (start > 0) {
        memmove(str, str + start, strlen(str + start) + 1);
    }
}

/* Safe copy: always terminates, never overflows. */
void copyText(char *dest, size_t size, const char *source) {
    if (size == 0) return;
    size_t i = 0;
    for (; i + 1 < size && source[i]; i++) dest[i] = source[i];
    dest[i] = '\0';
}

/*
   Reads one line. Handles end-of-input, discards anything longer than the
   buffer (so it cannot leak into the next prompt) and trims spaces.
*/
int getInput(const char *prompt, char *buffer, int size) {
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(buffer, size, stdin) == NULL) {
        buffer[0] = '\0';
        inputClosed = 1;
        return 0;
    }
    if (strchr(buffer, '\n') == NULL) {
        int ch;
        while ((ch = getchar()) != '\n' && ch != EOF) { }
    }
    trimNewline(buffer);
    trimSpaces(buffer);
    return 1;
}

/* Returns the menu number, or -1 when the input is not a valid number. */
int getChoice(void) {
    char buffer[30];
    char *end;
    getInput("Enter your choice: ", buffer, sizeof(buffer));
    if (buffer[0] == '\0') return -1;
    long value = strtol(buffer, &end, 10);
    if (*end != '\0' || value < 0 || value > 1000) return -1;
    return (int)value;
}

int askYesNo(const char *question) {
    printf("\n%s\n[1] Yes\n[2] No\n", question);
    return getChoice() == 1;
}

void pauseScreen(void) {
    char dummy[10];
    getInput("\nPress ENTER to continue...", dummy, sizeof(dummy));
}

void clearScreen(void) {
#ifdef _WIN32
    system("cls");
#else
    if (system("clear") != 0) { /* ignore: clearing the screen is cosmetic */ }
#endif
}

int isCancel(const char *text) {
    return strcmp(text, "X") == 0 || strcmp(text, "x") == 0;
}

/* Read an input line and report whether the user entered X. */
int getInputOrCancel(const char *prompt, char *buffer, int size) {
    char fullPrompt[250];
    snprintf(fullPrompt, sizeof(fullPrompt), "%s (Type X to return to main menu): ", prompt);
    getInput(fullPrompt, buffer, size);
    return isCancel(buffer);
}

/* Case-insensitive substring search. */
int containsIgnoreCase(const char *text, const char *search) {
    if (search == NULL || *search == '\0') return 1;
    size_t searchLength = strlen(search);
    for (; *text; text++) {
        size_t i = 0;
        while (i < searchLength && text[i] &&
               tolower((unsigned char)text[i]) == tolower((unsigned char)search[i])) {
            i++;
        }
        if (i == searchLength) return 1;
    }
    return 0;
}

int compareIgnoreCase(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* Keeps the pipe-separated data files safe from delimiter/control chars. */
void sanitizeField(char *value) {
    for (int i = 0; value[i]; i++) {
        if (value[i] == '|' || (unsigned char)value[i] < 32) {
            value[i] = ' ';
        }
    }
    trimSpaces(value);
}

/* Prompt for a required text field. Returns 1 on success. */
int readRequiredField(const char *label, char *buffer, int size) {
    getInput(label, buffer, size);
    sanitizeField(buffer);
    if (buffer[0] == '\0') {
        printf("This field cannot be empty.\n");
        return 0;
    }
    return 1;
}

void initializeFolders(void) {
    makeDirectory(BACKUP_FOLDER);
    makeDirectory(BARCODE_FOLDER);
}

/* =========================================
                 DATE AND TIME
========================================= */

void getCurrentDate(char *buffer, int size) {
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    strftime(buffer, size, "%m/%d/%Y", local);
}

void getCurrentDateTime(char *buffer, int size) {
    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    strftime(buffer, size, "%m/%d/%Y %H:%M:%S", local);
}

/* Reads "MM/DD/YYYY" (anything after the date is ignored). */
int parseDate(const char *text, struct tm *out) {
    int month, day, year;
    if (sscanf(text, "%d/%d/%d", &month, &day, &year) != 3) return 0;
    if (month < 1 || month > 12 || day < 1 || day > 31) return 0;
    if (year < 1970 || year > 2100) return 0;
    memset(out, 0, sizeof(*out));
    out->tm_mon = month - 1;
    out->tm_mday = day;
    out->tm_year = year - 1900;
    out->tm_hour = 12;
    out->tm_isdst = -1;
    return 1;
}

void addDaysToDate(const char *date, int days, char *buffer, int size) {
    struct tm value;
    if (!parseDate(date, &value)) {
        time_t now = time(NULL);
        value = *localtime(&now);
        value.tm_hour = 12;
        value.tm_min = 0;
        value.tm_sec = 0;
    }
    value.tm_mday += days;
    value.tm_isdst = -1;
    mktime(&value);
    strftime(buffer, size, "%m/%d/%Y", &value);
}

/* The moment a due date ends (23:59:59 of the due day). */
int getDueEnd(const Transaction *t, time_t *result) {
    struct tm due;
    if (!parseDate(t->dueAt, &due)) return 0;
    due.tm_hour = 23;
    due.tm_min = 59;
    due.tm_sec = 59;
    due.tm_isdst = -1;
    *result = mktime(&due);
    return *result != (time_t)-1;
}

int isOverdue(const Transaction *t) {
    time_t dueEnd;
    if (strcmp(t->status, "Borrowed") != 0) return 0;
    if (!getDueEnd(t, &dueEnd)) return 0;
    return time(NULL) > dueEnd;
}

int daysOverdue(const Transaction *t) {
    time_t dueEnd;
    if (!getDueEnd(t, &dueEnd)) return 0;
    if (time(NULL) <= dueEnd) return 0;
    return (int)((time(NULL) - dueEnd) / 86400) + 1;
}

/* =========================================
                  AUDIT LOG
========================================= */

void logAction(const char *format, ...) {
    FILE *file = fopen(AUDIT_FILE, "a");
    char stamp[40];
    va_list args;
    if (file == NULL) return;
    getCurrentDateTime(stamp, sizeof(stamp));
    fprintf(file, "%s | %s | ", stamp, currentAdmin[0] ? currentAdmin : "-");
    va_start(args, format);
    vfprintf(file, format, args);
    va_end(args);
    fputc('\n', file);
    fclose(file);
}

void viewAuditLog(void) {
    FILE *file = fopen(AUDIT_FILE, "r");
    char ring[AUDIT_VIEW_LINES][LINE_SIZE];
    char line[LINE_SIZE];
    int total = 0;

    printf("\n========================================\n");
    printf("     AUDIT LOG (LAST %d ENTRIES)\n", AUDIT_VIEW_LINES);
    printf("========================================\n");

    if (file == NULL) {
        printf("No audit entries yet.\n");
        return;
    }
    while (fgets(line, sizeof(line), file) != NULL) {
        trimNewline(line);
        copyText(ring[total % AUDIT_VIEW_LINES], LINE_SIZE, line);
        total++;
    }
    fclose(file);

    if (total == 0) {
        printf("No audit entries yet.\n");
        return;
    }
    int start = total > AUDIT_VIEW_LINES ? total - AUDIT_VIEW_LINES : 0;
    for (int i = start; i < total; i++) {
        printf("%s\n", ring[i % AUDIT_VIEW_LINES]);
    }
    printf("\nTotal entries in log: %d\n", total);
}

/* =========================================
        SAFE FILE SAVING AND BACKUPS
========================================= */

/*
   Records are written to "<file>.tmp" first and only swapped in when the
   whole write succeeded. A crash or full disk can no longer leave a
   half-written (corrupted) data file.
*/
FILE *beginSave(const char *dest, char *tmpPath, size_t size) {
    snprintf(tmpPath, size, "%s.tmp", dest);
    return fopen(tmpPath, "w");
}

int replaceFile(const char *tmpPath, const char *dest) {
#ifdef _WIN32
    return MoveFileExA(tmpPath, dest, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    return rename(tmpPath, dest) == 0;
#endif
}

int finishSave(FILE *file, const char *tmpPath, const char *dest) {
    int ok = (fflush(file) == 0 && ferror(file) == 0);
    if (fclose(file) != 0) ok = 0;
    if (!ok) {
        remove(tmpPath);
        return 0;
    }
    if (!replaceFile(tmpPath, dest)) {
        remove(tmpPath);
        return 0;
    }
    return 1;
}

int saveEquipment(void) {
    char tmp[260];
    FILE *file = beginSave(EQUIPMENT_FILE, tmp, sizeof(tmp));
    if (file == NULL) {
        printf("ERROR: Unable to write equipment records.\n");
        return 0;
    }
    for (int i = 0; i < equipmentCount; i++) {
        fprintf(file, "%s|%s|%s|%s|%s|%s|%s\n",
                equipment[i].id, equipment[i].name, equipment[i].location,
                equipment[i].condition, equipment[i].availability,
                equipment[i].dateRegistered, equipment[i].borrowedBy);
    }
    if (!finishSave(file, tmp, EQUIPMENT_FILE)) {
        printf("ERROR: Equipment records could not be saved.\n");
        return 0;
    }
    return 1;
}

int saveStudents(void) {
    char tmp[260];
    FILE *file = beginSave(STUDENT_FILE, tmp, sizeof(tmp));
    if (file == NULL) {
        printf("ERROR: Unable to write student records.\n");
        return 0;
    }
    for (int i = 0; i < studentCount; i++) {
        fprintf(file, "%s|%s|%s|%s|%d|%s\n",
                students[i].studentNo, students[i].name, students[i].program,
                students[i].yearLevel, students[i].age, students[i].gender);
    }
    if (!finishSave(file, tmp, STUDENT_FILE)) {
        printf("ERROR: Student records could not be saved.\n");
        return 0;
    }
    return 1;
}

int saveTransactions(void) {
    char tmp[260];
    FILE *file = beginSave(TRANSACTION_FILE, tmp, sizeof(tmp));
    if (file == NULL) {
        printf("ERROR: Unable to write transaction records.\n");
        return 0;
    }
    for (int i = 0; i < transactionCount; i++) {
        fprintf(file, "%s|%s|%s|%s|%s|%s|%s|%s|%s\n",
                transactions[i].transactionID, transactions[i].studentNo,
                transactions[i].equipmentID, transactions[i].borrowedAt,
                transactions[i].dueAt, transactions[i].returnedAt,
                transactions[i].returnCondition, transactions[i].status,
                transactions[i].remarks);
    }
    if (!finishSave(file, tmp, TRANSACTION_FILE)) {
        printf("ERROR: Transaction records could not be saved.\n");
        return 0;
    }
    return 1;
}

int copyFile(const char *source, const char *dest) {
    FILE *in = fopen(source, "rb");
    FILE *out;
    char buffer[4096];
    size_t n;
    int ok = 1;

    if (in == NULL) return 0;
    out = fopen(dest, "wb");
    if (out == NULL) {
        fclose(in);
        return 0;
    }
    while ((n = fread(buffer, 1, sizeof(buffer), in)) > 0) {
        if (fwrite(buffer, 1, n, out) != n) {
            ok = 0;
            break;
        }
    }
    fclose(in);
    if (fclose(out) != 0) ok = 0;
    return ok;
}

/* First start of each day: keep a dated copy of every data file. */
void backupDataFiles(void) {
    const char *files[] = { EQUIPMENT_FILE, STUDENT_FILE, TRANSACTION_FILE, AUDIT_FILE };
    char day[20];
    time_t now = time(NULL);
    strftime(day, sizeof(day), "%Y%m%d", localtime(&now));

    for (int i = 0; i < 4; i++) {
        char dest[300];
        if (access(files[i], F_OK) != 0) continue;
        snprintf(dest, sizeof(dest), "%s/%s_%s.bak", BACKUP_FOLDER, day, files[i]);
        if (access(dest, F_OK) == 0) continue;
        if (!copyFile(files[i], dest)) {
            printf("Warning: could not back up %s.\n", files[i]);
        }
    }
}

/* =========================================
              FILE LOADING
========================================= */

/*
   Splits a line on '|' and KEEPS empty fields, so one blank value can no
   longer shift every following field into the wrong place.
*/
int splitFields(char *line, char *fields[], int maxFields) {
    int count = 0;
    char *p = line;
    trimNewline(line);

    while (count < maxFields) {
        fields[count++] = p;
        char *bar = strchr(p, '|');
        if (bar == NULL) break;
        *bar = '\0';
        p = bar + 1;
    }
    return count;
}

int isBlankLine(const char *line) {
    while (*line) {
        if (!isspace((unsigned char)*line)) return 0;
        line++;
    }
    return 1;
}

/*
   Reads the next line. Returns 0 at end of file, 1 for a good line and
   -1 for a line that is too long (skipped completely).
*/
int readDataLine(FILE *file, char *line, int size) {
    if (fgets(line, size, file) == NULL) return 0;
    if (strchr(line, '\n') == NULL && !feof(file)) {
        int ch;
        while ((ch = fgetc(file)) != '\n' && ch != EOF) { }
        return -1;
    }
    return 1;
}

void reportSkipped(const char *fileName, int skipped) {
    if (skipped > 0) {
        printf("WARNING: %d damaged/duplicate line(s) in %s were skipped.\n", skipped, fileName);
        printf("         The original is kept in the %s folder.\n", BACKUP_FOLDER);
    }
}

int findEquipment(const char *id);
int findStudent(const char *studentNo);

void loadEquipment(void) {
    FILE *file = fopen(EQUIPMENT_FILE, "r");
    char line[LINE_SIZE];
    int skipped = 0;
    int status;
    equipmentCount = 0;

    if (file == NULL) return;
    while ((status = readDataLine(file, line, sizeof(line))) != 0) {
        char *f[10];
        if (status < 0) { skipped++; continue; }
        if (isBlankLine(line)) continue;

        int n = splitFields(line, f, 10);
        /* 7 fields = current format, 8 = older file that had Category. */
        if (n != 7 && n != 8) { skipped++; continue; }

        int offset = (n == 8) ? 1 : 0;
        Equipment e = {0};
        copyText(e.id, sizeof(e.id), f[0]);
        copyText(e.name, sizeof(e.name), f[1]);
        copyText(e.location, sizeof(e.location), f[2 + offset]);
        copyText(e.condition, sizeof(e.condition), f[3 + offset]);
        copyText(e.availability, sizeof(e.availability), f[4 + offset]);
        copyText(e.dateRegistered, sizeof(e.dateRegistered), f[5 + offset]);
        copyText(e.borrowedBy, sizeof(e.borrowedBy), f[6 + offset]);

        if (e.id[0] == '\0' || findEquipment(e.id) != -1) {
            skipped++;
            continue;
        }
        if (!reserveEquipment(equipmentCount + 1)) {
            printf("ERROR: Out of memory while loading equipment.\n");
            break;
        }
        equipment[equipmentCount++] = e;
    }
    fclose(file);
    reportSkipped(EQUIPMENT_FILE, skipped);
}

void loadStudents(void) {
    FILE *file = fopen(STUDENT_FILE, "r");
    char line[LINE_SIZE];
    int skipped = 0;
    int status;
    studentCount = 0;

    if (file == NULL) return;
    while ((status = readDataLine(file, line, sizeof(line))) != 0) {
        char *f[10];
        if (status < 0) { skipped++; continue; }
        if (isBlankLine(line)) continue;
        if (splitFields(line, f, 10) != 6) { skipped++; continue; }

        Student s = {0};
        copyText(s.studentNo, sizeof(s.studentNo), f[0]);
        copyText(s.name, sizeof(s.name), f[1]);
        copyText(s.program, sizeof(s.program), f[2]);
        copyText(s.yearLevel, sizeof(s.yearLevel), f[3]);
        s.age = atoi(f[4]);
        copyText(s.gender, sizeof(s.gender), f[5]);

        if (s.studentNo[0] == '\0' || findStudent(s.studentNo) != -1) {
            skipped++;
            continue;
        }
        if (!reserveStudents(studentCount + 1)) {
            printf("ERROR: Out of memory while loading students.\n");
            break;
        }
        students[studentCount++] = s;
    }
    fclose(file);
    reportSkipped(STUDENT_FILE, skipped);
}

void loadTransactions(void) {
    FILE *file = fopen(TRANSACTION_FILE, "r");
    char line[LINE_SIZE];
    int skipped = 0;
    int status;
    transactionCount = 0;

    if (file == NULL) return;
    while ((status = readDataLine(file, line, sizeof(line))) != 0) {
        char *f[12];
        if (status < 0) { skipped++; continue; }
        if (isBlankLine(line)) continue;

        int n = splitFields(line, f, 12);
        /* 9 fields = current format, 7 = older file (no due date/remarks). */
        if (n != 7 && n != 9) { skipped++; continue; }

        Transaction t = {0};
        copyText(t.transactionID, sizeof(t.transactionID), f[0]);
        copyText(t.studentNo, sizeof(t.studentNo), f[1]);
        copyText(t.equipmentID, sizeof(t.equipmentID), f[2]);
        copyText(t.borrowedAt, sizeof(t.borrowedAt), f[3]);

        if (n == 9) {
            copyText(t.dueAt, sizeof(t.dueAt), f[4]);
            copyText(t.returnedAt, sizeof(t.returnedAt), f[5]);
            copyText(t.returnCondition, sizeof(t.returnCondition), f[6]);
            copyText(t.status, sizeof(t.status), f[7]);
            copyText(t.remarks, sizeof(t.remarks), f[8]);
        } else {
            copyText(t.returnedAt, sizeof(t.returnedAt), f[4]);
            copyText(t.returnCondition, sizeof(t.returnCondition), f[5]);
            copyText(t.status, sizeof(t.status), f[6]);
            copyText(t.remarks, sizeof(t.remarks), "-");
            if (strcmp(t.status, "Borrowed") == 0) {
                addDaysToDate(t.borrowedAt, LOAN_DAYS, t.dueAt, sizeof(t.dueAt));
            } else {
                copyText(t.dueAt, sizeof(t.dueAt), "-");
            }
        }

        if (t.transactionID[0] == '\0' ||
            (strcmp(t.status, "Borrowed") != 0 &&
             strcmp(t.status, "Returned") != 0 &&
             strcmp(t.status, "Lost") != 0)) {
            skipped++;
            continue;
        }
        if (!reserveTransactions(transactionCount + 1)) {
            printf("ERROR: Out of memory while loading transactions.\n");
            break;
        }
        transactions[transactionCount++] = t;
    }
    fclose(file);
    reportSkipped(TRANSACTION_FILE, skipped);
}

/* =========================================
              SEARCH FUNCTIONS
========================================= */

int findEquipment(const char *id) {
    for (int i = 0; i < equipmentCount; i++) {
        if (compareIgnoreCase(equipment[i].id, id) == 0) return i;
    }
    return -1;
}

int findStudent(const char *studentNo) {
    for (int i = 0; i < studentCount; i++) {
        if (compareIgnoreCase(students[i].studentNo, studentNo) == 0) return i;
    }
    return -1;
}

/* Most recent transaction of this equipment with the given status. */
int findTransactionByEquipment(const char *equipmentID, const char *status) {
    for (int i = transactionCount - 1; i >= 0; i--) {
        if (strcmp(transactions[i].equipmentID, equipmentID) == 0 &&
            strcmp(transactions[i].status, status) == 0) {
            return i;
        }
    }
    return -1;
}

int findActiveTransaction(const char *studentNo, const char *equipmentID) {
    for (int i = 0; i < transactionCount; i++) {
        if (strcmp(transactions[i].studentNo, studentNo) == 0 &&
            strcmp(transactions[i].equipmentID, equipmentID) == 0 &&
            strcmp(transactions[i].status, "Borrowed") == 0) {
            return i;
        }
    }
    return -1;
}

/* Borrowed or Lost means the loan is not settled yet. */
int hasOpenLoan(const char *equipmentID) {
    for (int i = 0; i < transactionCount; i++) {
        if (strcmp(transactions[i].equipmentID, equipmentID) == 0 &&
            (strcmp(transactions[i].status, "Borrowed") == 0 ||
             strcmp(transactions[i].status, "Lost") == 0)) {
            return 1;
        }
    }
    return 0;
}

int countStudentTransactions(const char *studentNo, const char *status) {
    int count = 0;
    for (int i = 0; i < transactionCount; i++) {
        if (strcmp(transactions[i].studentNo, studentNo) == 0 &&
            strcmp(transactions[i].status, status) == 0) {
            count++;
        }
    }
    return count;
}

int countStudentOverdue(const char *studentNo) {
    int count = 0;
    for (int i = 0; i < transactionCount; i++) {
        if (strcmp(transactions[i].studentNo, studentNo) == 0 &&
            isOverdue(&transactions[i])) {
            count++;
        }
    }
    return count;
}

/* =========================================
              DISPLAY FUNCTIONS
========================================= */

void displayBorrowerDetails(const char *studentNo) {
    int studentIndex = findStudent(studentNo);
    if (studentIndex == -1) {
        printf("Borrowed By: Student record not found (%s)\n", studentNo);
        return;
    }
    printf("Borrowed By (Borrower's Name): %s\n", students[studentIndex].name);
    printf("Student ID Number: %s\n", students[studentIndex].studentNo);
    printf("Program and Year Level: %s - %s\n",
           students[studentIndex].program, students[studentIndex].yearLevel);
}

void displayEquipmentDetails(int index) {
    if (index < 0 || index >= equipmentCount) return;

    printf("\n========================================\n");
    printf("          EQUIPMENT INFORMATION\n");
    printf("========================================\n");
    printf("Equipment ID: %s\n", equipment[index].id);
    printf("Name: %s\n", equipment[index].name);
    printf("Location: %s\n", equipment[index].location);
    printf("Condition: %s\n", equipment[index].condition);
    printf("Availability: %s\n", equipment[index].availability);
    printf("Date Registered: %s\n", equipment[index].dateRegistered);

    if (strcmp(equipment[index].borrowedBy, "-") != 0) {
        displayBorrowerDetails(equipment[index].borrowedBy);
        int t = findTransactionByEquipment(equipment[index].id, "Borrowed");
        if (t != -1) {
            printf("Borrowed At: %s\n", transactions[t].borrowedAt);
            printf("Due Date: %s%s\n", transactions[t].dueAt,
                   isOverdue(&transactions[t]) ? "   ** OVERDUE **" : "");
        }
    } else {
        printf("Borrowed By (Borrower's Name): ----\n");
        printf("Student ID Number: ----\n");
        printf("Program and Year Level: ----\n");
    }
    printf("========================================\n");
}

void displayStudentDetails(int index) {
    if (index < 0 || index >= studentCount) return;

    int active = countStudentTransactions(students[index].studentNo, "Borrowed");
    int overdue = countStudentOverdue(students[index].studentNo);
    int lost = countStudentTransactions(students[index].studentNo, "Lost");

    printf("\n========================================\n");
    printf("            STUDENT INFORMATION\n");
    printf("========================================\n");
    printf("Name: %s\n", students[index].name);
    printf("Student No.: %s\n", students[index].studentNo);
    printf("Program: %s\n", students[index].program);
    printf("Year Level: %s\n", students[index].yearLevel);
    printf("Age: %d\n", students[index].age);
    printf("Gender: %s\n", students[index].gender);
    printf("Items on loan: %d (overdue: %d)\n", active, overdue);
    if (lost > 0) {
        printf("Unresolved LOST items: %d\n", lost);
    }
    printf("========================================\n");
}

/* =========================================
            ID GENERATION
========================================= */

void generateEquipmentID(char *buffer, int size) {
    int highest = 0;
    for (int i = 0; i < equipmentCount; i++) {
        int number = 0;
        if (sscanf(equipment[i].id, "EQ-%d", &number) == 1 && number > highest) {
            highest = number;
        }
    }
    snprintf(buffer, size, "EQ-%04d", highest + 1);
}

/* Based on the highest existing number, so IDs are never reused. */
void generateTransactionID(char *buffer, int size) {
    int highest = 0;
    for (int i = 0; i < transactionCount; i++) {
        int number = 0;
        if (sscanf(transactions[i].transactionID, "TR-%d", &number) == 1 && number > highest) {
            highest = number;
        }
    }
    snprintf(buffer, size, "TR-%06d", highest + 1);
}

/* =========================================
1. REGISTER EQUIPMENT
========================================= */

void registerEquipment(void) {
    if (!reserveEquipment(equipmentCount + 1)) {
        printf("\nOut of memory. Cannot register more equipment.\n");
        return;
    }

    Equipment e = {0};
    char choiceBuffer[30];
    generateEquipmentID(e.id, sizeof(e.id));

    printf("\n========================================\n");
    printf("          REGISTER NEW EQUIPMENT\n");
    printf("========================================\n");
    printf("Equipment ID: %s\n", e.id);

    if (getInputOrCancel("Equipment Name", e.name, sizeof(e.name))) {
        printf("\nRegistration cancelled. Returning to main menu.\n");
        return;
    }
    sanitizeField(e.name);
    if (e.name[0] == '\0') {
        printf("Equipment name cannot be empty.\n");
        return;
    }

    if (getInputOrCancel("Location", e.location, sizeof(e.location))) {
        printf("\nRegistration cancelled. Returning to main menu.\n");
        return;
    }
    sanitizeField(e.location);
    if (e.location[0] == '\0') {
        printf("Location cannot be empty.\n");
        return;
    }

    printf("\nCondition:\n");
    printf("[1] Functional\n");
    printf("[2] Damaged\n");
    if (getInputOrCancel("Select condition [1-2]", choiceBuffer, sizeof(choiceBuffer))) {
        printf("\nRegistration cancelled. Returning to main menu.\n");
        return;
    }

    if (strcmp(choiceBuffer, "1") == 0) {
        copyText(e.condition, sizeof(e.condition), "Functional");
        copyText(e.availability, sizeof(e.availability), "Available");
    } else if (strcmp(choiceBuffer, "2") == 0) {
        copyText(e.condition, sizeof(e.condition), "Damaged");
        copyText(e.availability, sizeof(e.availability), "Under Maintenance");
    } else {
        printf("Invalid selection. Registration cancelled.\n");
        return;
    }

    getCurrentDate(e.dateRegistered, sizeof(e.dateRegistered));
    copyText(e.borrowedBy, sizeof(e.borrowedBy), "-");
    equipment[equipmentCount++] = e;

    if (!saveEquipment()) {
        equipmentCount--;
        printf("Registration FAILED. Nothing was saved.\n");
        return;
    }

    logAction("REGISTER_EQUIPMENT | %s | %s", e.id, e.name);
    printf("\nEquipment successfully registered!\n");
    printf("Assigned Equipment ID: %s\n", e.id);
    printf("Use menu option [2] to print its barcode label.\n");
}

/* =========================================
             BARCODE GENERATION / PRINTING
========================================= */

int generateBarcode(int index) {
    if (index < 0 || index >= equipmentCount) return 0;
    char output[260], command[700];
#ifdef _WIN32
    char bmpOutput[260];
    snprintf(output, sizeof(output), "%s\\%s.png", BARCODE_FOLDER, equipment[index].id);
    snprintf(bmpOutput, sizeof(bmpOutput), "%s\\%s.bmp", BARCODE_FOLDER, equipment[index].id);
    snprintf(command, sizeof(command), "zint -b 20 --notext -d \"%s\" -o \"%s\" >NUL 2>&1",
             equipment[index].id, output);
    if (system(command) != 0) {
        printf("Barcode generation failed for %s.\n", equipment[index].id);
        printf("Check that Zint is installed and available in PATH.\n");
        return 0;
    }
    /* BMP is used by the silent Windows GDI printer routine. */
    snprintf(command, sizeof(command), "zint -b 20 --notext -d \"%s\" -o \"%s\" >NUL 2>&1",
             equipment[index].id, bmpOutput);
#else
    snprintf(output, sizeof(output), "%s/%s.png", BARCODE_FOLDER, equipment[index].id);
    snprintf(command, sizeof(command), "zint -b 20 --notext -d '%s' -o '%s' >/dev/null 2>&1",
             equipment[index].id, output);
#endif
    if (system(command) == 0) {
        printf("Generated: %s\n", output);
        return 1;
    }
    printf("Barcode generation failed for %s.\n", equipment[index].id);
    printf("Check that Zint is installed and available in PATH.\n");
    return 0;
}

void generateBarcodesMenu(void) {
    printf("\n========================================\n");
    printf("             GENERATE BARCODE\n");
    printf("========================================\n");
    printf("[1] Generate Barcode for All Equipment\n");
    printf("[2] Generate Barcode for Selected Equipment\n");
    printf("[3] View Generated Barcodes\n");
    printf("[4] Back to Main Menu\n");
    int choice = getChoice();
    if (choice == 4) return;
    if (equipmentCount == 0) {
        printf("No equipment registered.\n");
        return;
    }
    if (choice == 1) {
        int success = 0;
        for (int i = 0; i < equipmentCount; i++)
            if (generateBarcode(i)) success++;
        printf("\nSuccessfully generated: %d/%d\n", success, equipmentCount);
        logAction("GENERATE_BARCODES | ALL | %d/%d", success, equipmentCount);
    } else if (choice == 2) {
        char id[100];
        getInput("Enter Equipment ID: ", id, sizeof(id));
        int index = findEquipment(id);
        if (index == -1) printf("Equipment not found.\n");
        else if (generateBarcode(index)) logAction("GENERATE_BARCODE | %s", id);
    } else if (choice == 3) {
        int found = 0;
        printf("\nGENERATED BARCODE FILES\n");
        for (int i = 0; i < equipmentCount; i++) {
            char path[260];
#ifdef _WIN32
            snprintf(path, sizeof(path), "%s\\%s.png", BARCODE_FOLDER, equipment[i].id);
#else
            snprintf(path, sizeof(path), "%s/%s.png", BARCODE_FOLDER, equipment[i].id);
#endif
            if (access(path, F_OK) == 0) {
                printf("%s - %s\n", equipment[i].id, equipment[i].name);
                found++;
            }
        }
        printf("\nTotal generated barcodes: %d\n", found);
    } else printf("Invalid choice.\n");
}


void openFile(const char *path) {
#ifdef _WIN32
    if ((INT_PTR)ShellExecuteA(NULL, "open", path, NULL, NULL, SW_SHOWNORMAL) <= 32) {
        printf("Could not open it automatically. Open %s manually.\n", path);
    }
#elif defined(__APPLE__)
    char command[300];
    snprintf(command, sizeof(command), "open '%s' >/dev/null 2>&1", path);
    if (system(command) != 0) printf("Could not open %s automatically.\n", path);
#else
    char command[300];
    snprintf(command, sizeof(command), "xdg-open '%s' >/dev/null 2>&1", path);
    if (system(command) != 0) printf("Could not open %s automatically.\n", path);
#endif
}

void writeHtmlEscaped(FILE *file, const char *text) {
    for (; *text; text++) {
        switch (*text) {
            case '<': fputs("&lt;", file); break;
            case '>': fputs("&gt;", file); break;
            case '&': fputs("&amp;", file); break;
            case '"': fputs("&quot;", file); break;
            case '\'': fputs("&#39;", file); break;
            default: fputc(*text, file);
        }
    }
}

int createLabelSheet(const int *selected) {
    FILE *file = fopen(HTML_FILE, "w");
    if (!file) {
        printf("Unable to create %s.\n", HTML_FILE);
        return 0;
    }
    fprintf(file,
        "<!DOCTYPE html><html><head><meta charset='UTF-8'>"
        "<title>Equipment Barcode Labels</title><style>"
        "@page{size:auto;margin:14mm;}"
        "body{font-family:Arial,sans-serif;margin:0;color:#222;}"
        "h1{font-size:27px;margin:0 0 30px 0;}"
        ".sheet{display:grid;grid-template-columns:repeat(2, minmax(0, 1fr));"
        "gap:16px 18px;align-items:start;}"
        ".label{height:150px;border:1px solid #999;box-sizing:border-box;"
        "padding:12px 10px 8px;text-align:center;page-break-inside:avoid;"
        "break-inside:avoid;display:flex;flex-direction:column;align-items:center;}"
        ".name{font-size:17px;font-weight:bold;line-height:21px;white-space:nowrap;"
        "overflow:hidden;text-overflow:ellipsis;max-width:100%%;}"
        ".barcode{width:78%%;height:65px;object-fit:fill;margin-top:7px;}"
        ".id{font-size:17px;font-weight:bold;letter-spacing:3px;line-height:21px;margin-top:2px;}"
        ".location{font-size:14px;line-height:18px;margin-top:1px;}"
        "@media print{.label{border:1px solid #999;} }"
        "</style></head><body><h1>Equipment Barcode Labels</h1><div class='sheet'>");

    int found = 0;
    for (int i = 0; i < equipmentCount; i++) {
        if (!selected[i]) continue;
        char path[260];
#ifdef _WIN32
        snprintf(path, sizeof(path), "%s\\%s.png", BARCODE_FOLDER, equipment[i].id);
#else
        snprintf(path, sizeof(path), "%s/%s.png", BARCODE_FOLDER, equipment[i].id);
#endif
        if (access(path, F_OK) != 0) continue;
        fprintf(file, "<div class='label'><div class='name'>");
        writeHtmlEscaped(file, equipment[i].name);
        fprintf(file, "</div><img class='barcode' src='");
        writeHtmlEscaped(file, path);
        fprintf(file, "'><div class='id'>");
        writeHtmlEscaped(file, equipment[i].id);
        fprintf(file, "</div><div class='location'>");
        writeHtmlEscaped(file, equipment[i].location);
        fprintf(file, "</div></div>");
        found++;
    }
    fprintf(file, "</div></body></html>");
    if (fclose(file) != 0) {
        printf("Error while writing %s.\n", HTML_FILE);
        return 0;
    }
    if (!found) {
        remove(HTML_FILE);
        printf("No generated barcodes found for the selected equipment.\n");
        return 0;
    }
    printf("HTML file created: %s\nLabels included: %d\n", HTML_FILE, found);
    return 1;
}

#ifdef _WIN32
/* Sends one silent GDI print job to the Windows default printer. */
int printSelectedBarcodes(const int *selected) {
    DWORD printerBytes = 0;
    GetDefaultPrinterA(NULL, &printerBytes);
    if (printerBytes == 0) {
        printf("No default printer is configured in Windows.\n");
        return 0;
    }
    char *printerName = (char *)malloc(printerBytes);
    if (!printerName) return 0;
    if (!GetDefaultPrinterA(printerName, &printerBytes)) {
        free(printerName);
        printf("Unable to read the Windows default printer.\n");
        return 0;
    }

    HDC printerDC = CreateDCA("WINSPOOL", printerName, NULL, NULL);
    free(printerName);
    if (!printerDC) {
        printf("Unable to connect to the default printer.\n");
        return 0;
    }

    DOCINFOA doc;
    memset(&doc, 0, sizeof(doc));
    doc.cbSize = sizeof(doc);
    doc.lpszDocName = "Equipment Barcode Labels";
    if (StartDocA(printerDC, &doc) <= 0) {
        DeleteDC(printerDC);
        printf("Windows could not start the print job.\n");
        return 0;
    }

    const int dpiX = GetDeviceCaps(printerDC, LOGPIXELSX);
    const int dpiY = GetDeviceCaps(printerDC, LOGPIXELSY);
    const int pageWidth = GetDeviceCaps(printerDC, HORZRES);
    const int pageHeight = GetDeviceCaps(printerDC, VERTRES);
    const int marginX = dpiX / 4;
    const int marginY = dpiY / 4;
    const int labelW = (pageWidth - 2 * marginX - dpiX / 8) / 2;
    const int labelH = (int)(1.55 * dpiY);
    const int gapX = dpiX / 8;
    const int gapY = dpiY / 8;
    const int columns = 2;
    const int rows = (pageHeight - 2 * marginY + gapY) / (labelH + gapY);
    const int perPage = columns * (rows > 0 ? rows : 1);
    int printed = 0, pageOpen = 0, pagePosition = 0;
    int failed = 0;

    for (int i = 0; i < equipmentCount; i++) {
        if (!selected[i]) continue;
        char bmpPath[260];
        snprintf(bmpPath, sizeof(bmpPath), "%s\\%s.bmp", BARCODE_FOLDER, equipment[i].id);
        if (access(bmpPath, F_OK) != 0) {
            printf("Print skipped; generate barcode first: %s\n", equipment[i].id);
            failed++;
            continue;
        }
        HBITMAP bitmap = (HBITMAP)LoadImageA(NULL, bmpPath, IMAGE_BITMAP, 0, 0,
                                             LR_LOADFROMFILE | LR_CREATEDIBSECTION);
        if (!bitmap) {
            printf("Unable to load barcode image: %s\n", equipment[i].id);
            failed++;
            continue;
        }
        if (!pageOpen || pagePosition >= perPage) {
            if (pageOpen) EndPage(printerDC);
            if (StartPage(printerDC) <= 0) {
                DeleteObject(bitmap);
                failed++;
                break;
            }
            pageOpen = 1;
            pagePosition = 0;
        }

        BITMAP bm;
        GetObjectA(bitmap, sizeof(bm), &bm);
        HDC memoryDC = CreateCompatibleDC(printerDC);
        if (!memoryDC) {
            DeleteObject(bitmap);
            failed++;
            continue;
        }
        HGDIOBJ oldObject = SelectObject(memoryDC, bitmap);
        int col = pagePosition % columns;
        int row = pagePosition / columns;
        int x = marginX + col * (labelW + gapX);
        int y = marginY + row * (labelH + gapY);

        /* Draw a complete label: border, equipment name, barcode, ID and location. */
        int oldBkMode = SetBkMode(printerDC, TRANSPARENT);
        SetTextColor(printerDC, RGB(25, 25, 25));
        Rectangle(printerDC, x, y, x + labelW, y + labelH);

        HFONT nameFont = CreateFontA(-(int)(0.15 * dpiY), 0, 0, 0, FW_BOLD,
            FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
        HFONT idFont = CreateFontA(-(int)(0.16 * dpiY), 0, 0, 0, FW_BOLD,
            FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
        HFONT locationFont = CreateFontA(-(int)(0.13 * dpiY), 0, 0, 0, FW_NORMAL,
            FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, "Arial");
        RECT textRect;

        if (nameFont) {
            HGDIOBJ oldFont = SelectObject(printerDC, nameFont);
            textRect.left = x + dpiX / 20; textRect.right = x + labelW - dpiX / 20;
            textRect.top = y + dpiY / 20; textRect.bottom = y + dpiY / 4;
            DrawTextA(printerDC, equipment[i].name, -1, &textRect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(printerDC, oldFont);
            DeleteObject(nameFont);
        }

        int imageW = labelW - dpiX / 2;
        int imageH = (int)(0.62 * dpiY);
        int imageX = x + (labelW - imageW) / 2;
        int imageY = y + (int)(0.30 * dpiY);
        SetStretchBltMode(printerDC, HALFTONE);
        int imageOK = StretchBlt(printerDC, imageX, imageY, imageW, imageH,
                                 memoryDC, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);

        if (idFont) {
            HGDIOBJ oldFont = SelectObject(printerDC, idFont);
            SetTextCharacterExtra(printerDC, (int)(0.025 * dpiX));
            textRect.left = x + dpiX / 20; textRect.right = x + labelW - dpiX / 20;
            textRect.top = y + (int)(0.96 * dpiY); textRect.bottom = y + (int)(1.22 * dpiY);
            DrawTextA(printerDC, equipment[i].id, -1, &textRect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SetTextCharacterExtra(printerDC, 0);
            SelectObject(printerDC, oldFont);
            DeleteObject(idFont);
        }
        if (locationFont) {
            HGDIOBJ oldFont = SelectObject(printerDC, locationFont);
            textRect.left = x + dpiX / 20; textRect.right = x + labelW - dpiX / 20;
            textRect.top = y + (int)(1.22 * dpiY); textRect.bottom = y + labelH - dpiY / 20;
            DrawTextA(printerDC, equipment[i].location, -1, &textRect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            SelectObject(printerDC, oldFont);
            DeleteObject(locationFont);
        }
        SetBkMode(printerDC, oldBkMode);
        if (!imageOK) failed++;
        else printed++;
        SelectObject(memoryDC, oldObject);
        DeleteDC(memoryDC);
        DeleteObject(bitmap);
        pagePosition++;
    }

    if (pageOpen) EndPage(printerDC);
    int jobResult = EndDoc(printerDC);
    DeleteDC(printerDC);
    if (jobResult <= 0) {
        printf("Windows reported an error while submitting the print job.\n");
        return 0;
    }
    printf("Print job sent silently to the default printer.\n");
    printf("Barcode images printed: %d | Skipped/failed: %d\n", printed, failed);
    return printed > 0 && failed == 0;
}
#else
int printSelectedBarcodes(const int *selected) {
    (void)selected;
    printf("Direct printer output is supported on Windows only.\n");
    return 0;
}
#endif

void printBarcodesMenu(void) {
    if (equipmentCount == 0) {
        printf("No equipment registered.\n");
        return;
    }
    int *selected = calloc((size_t)equipmentCount, sizeof(int));
    if (!selected) {
        printf("Out of memory.\n");
        return;
    }
    printf("\n========================================\n");
    printf("              PRINT BARCODE\n");
    printf("========================================\n");
    printf("[1] Print all barcodes\n");
    printf("[2] Print selected barcodes\n");
    printf("[3] Back to Main Menu\n");
    int choice = getChoice();
    if (choice == 3) {
        free(selected);
        return;
    }
    if (choice == 1) {
        for (int i = 0; i < equipmentCount; i++) selected[i] = 1;
    } else if (choice == 2) {
        printf("\nEnter equipment IDs one at a time. Type X when finished.\n");
        while (!inputClosed) {
            char id[100];
            getInput("Equipment ID (or X to finish): ", id, sizeof(id));
            if (isCancel(id)) break;
            if (!id[0]) continue;
            int index = findEquipment(id);
            if (index == -1) {
                printf("Equipment ID not found. Try again.\n");
                continue;
            }
            if (selected[index]) {
                printf("%s is already selected.\n", id);
                continue;
            }
            char path[260];
#ifdef _WIN32
            snprintf(path, sizeof(path), "%s\\%s.png", BARCODE_FOLDER, id);
#else
            snprintf(path, sizeof(path), "%s/%s.png", BARCODE_FOLDER, id);
#endif
            if (access(path, F_OK) != 0) {
                printf("Barcode for %s has not been generated.\n", id);
                continue;
            }
            selected[index] = 1;
            printf("Selected: %s\n", id);
        }
    } else {
        printf("Invalid choice.\n");
        free(selected);
        return;
    }
    int selectedCount = 0;
    for (int i = 0; i < equipmentCount; i++) if (selected[i]) selectedCount++;
    if (!selectedCount) {
        printf("No barcodes selected.\n");
        free(selected);
        return;
    }
    printf("\n========================================\n");
    printf("          BARCODE PRINT OPTIONS\n");
    printf("========================================\n");
    printf("[1] Print barcode images directly to printer\n");
    printf("[2] Create and open HTML file\n");
    printf("[3] Cancel / Return\n");
    int outputChoice = getChoice();
    if (outputChoice == 1) {
        if (printSelectedBarcodes(selected))
            logAction("PRINT_BARCODES | DIRECT | %d", selectedCount);
    } else if (outputChoice == 2) {
        if (createLabelSheet(selected)) {
            logAction("PRINT_BARCODES | HTML | %d", selectedCount);
            openFile(HTML_FILE);
        }
    } else if (outputChoice != 3) printf("Invalid choice.\n");
    free(selected);
}

/* =========================================
          VIEW / SEARCH EQUIPMENT
========================================= */

void viewEquipmentRecords(void) {
    int available = 0, borrowed = 0, maintenance = 0, lost = 0;

    printf("\n====================================================================================================\n");
    printf("                                        EQUIPMENT RECORDS\n");
    printf("====================================================================================================\n");

    if (equipmentCount == 0) {
        printf("No equipment registered.\n");
        return;
    }

    printf("%-9s | %-24s | %-18s | %-10s | %-17s | %-12s\n",
           "ID", "NAME", "LOCATION", "CONDITION", "AVAILABILITY", "BORROWED BY");
    printf("----------------------------------------------------------------------------------------------------\n");

    for (int i = 0; i < equipmentCount; i++) {
        printf("%-9.9s | %-24.24s | %-18.18s | %-10.10s | %-17.17s | %-12.12s\n",
               equipment[i].id, equipment[i].name, equipment[i].location,
               equipment[i].condition, equipment[i].availability, equipment[i].borrowedBy);

        if (strcmp(equipment[i].availability, "Available") == 0) available++;
        else if (strcmp(equipment[i].availability, "Borrowed") == 0) borrowed++;
        else if (strcmp(equipment[i].availability, "Lost") == 0) lost++;
        else maintenance++;
    }

    printf("----------------------------------------------------------------------------------------------------\n");
    printf("Total: %d | Available: %d | Borrowed: %d | Under Maintenance: %d | Lost: %d\n",
           equipmentCount, available, borrowed, maintenance, lost);
}

void searchEquipment(void) {
    char search[TEXT_SIZE];

    printf("\n========================================\n");
    printf("            SEARCH EQUIPMENT\n");
    printf("========================================\n");
    printf("[1] Search by Equipment ID\n");
    printf("[2] Search by Equipment Name\n");

    int choice = getChoice();
    if (choice == 1) {
        getInput("Enter Equipment ID: ", search, sizeof(search));
        int index = findEquipment(search);
        if (index == -1) {
            printf("Equipment not found.\n");
        } else {
            displayEquipmentDetails(index);
        }
    } else if (choice == 2) {
        getInput("Enter Equipment Name: ", search, sizeof(search));
        int found = 0;
        for (int i = 0; i < equipmentCount; i++) {
            if (containsIgnoreCase(equipment[i].name, search)) {
                displayEquipmentDetails(i);
                found++;
            }
        }
        if (!found) {
            printf("No matching equipment found.\n");
        }
    } else {
        printf("Invalid choice.\n");
    }
}

/* =========================================
          UPDATE EQUIPMENT
========================================= */

void updateEquipment(void) {
    char id[100];
    char value[TEXT_SIZE];

    printf("\n========================================\n");
    printf("        UPDATE EQUIPMENT INFORMATION\n");
    printf("========================================\n");

    getInput("Enter Equipment ID: ", id, sizeof(id));
    int index = findEquipment(id);
    if (index == -1) {
        printf("Equipment not found.\n");
        return;
    }

    displayEquipmentDetails(index);
    printf("\n[1] Update Equipment Name\n");
    printf("[2] Update Location\n");
    printf("[3] Update Condition\n");
    printf("[4] Back\n");

    int choice = getChoice();
    Equipment backup = equipment[index];

    switch (choice) {
        case 1:
            if (!readRequiredField("New Equipment Name: ", value, sizeof(equipment[index].name))) return;
            copyText(equipment[index].name, sizeof(equipment[index].name), value);
            break;
        case 2:
            if (!readRequiredField("New Location: ", value, sizeof(equipment[index].location))) return;
            copyText(equipment[index].location, sizeof(equipment[index].location), value);
            break;
        case 3: {
            const char *availability = equipment[index].availability;
            if (strcmp(availability, "Borrowed") == 0 || strcmp(availability, "Lost") == 0) {
                printf("Cannot update condition while equipment is %s.\n", availability);
                return;
            }
            printf("[1] Functional\n");
            printf("[2] Damaged\n");
            int conditionChoice = getChoice();
            if (conditionChoice == 1) {
                copyText(equipment[index].condition, sizeof(equipment[index].condition), "Functional");
                if (strcmp(availability, "Under Maintenance") == 0) {
                    copyText(equipment[index].availability, sizeof(equipment[index].availability), "Available");
                }
            } else if (conditionChoice == 2) {
                copyText(equipment[index].condition, sizeof(equipment[index].condition), "Damaged");
                copyText(equipment[index].availability, sizeof(equipment[index].availability), "Under Maintenance");
            } else {
                printf("Invalid choice.\n");
                return;
            }
            break;
        }
        case 4:
            return;
        default:
            printf("Invalid choice.\n");
            return;
    }

    if (!saveEquipment()) {
        equipment[index] = backup;
        printf("Update FAILED. Nothing was changed.\n");
        return;
    }
    logAction("UPDATE_EQUIPMENT | %s | option %d", equipment[index].id, choice);
    printf("\nEquipment information successfully updated!\n");
}

/* =========================================
          DELETE EQUIPMENT
========================================= */

void deleteEquipment(void) {
    char id[100];

    printf("\n========================================\n");
    printf("          DELETE EQUIPMENT RECORD\n");
    printf("========================================\n");

    getInput("Enter Equipment ID: ", id, sizeof(id));
    int index = findEquipment(id);
    if (index == -1) {
        printf("Equipment not found.\n");
        return;
    }
    if (hasOpenLoan(equipment[index].id)) {
        printf("Cannot delete equipment that is borrowed or reported lost.\n");
        return;
    }

    displayEquipmentDetails(index);
    if (!askYesNo("Are you sure you want to delete this record?")) {
        printf("Deletion cancelled.\n");
        return;
    }

    Equipment removed = equipment[index];
    for (int i = index; i < equipmentCount - 1; i++) {
        equipment[i] = equipment[i + 1];
    }
    equipmentCount--;

    if (!saveEquipment()) {
        for (int i = equipmentCount; i > index; i--) {
            equipment[i] = equipment[i - 1];
        }
        equipment[index] = removed;
        equipmentCount++;
        printf("Deletion FAILED. The record was kept.\n");
        return;
    }

    logAction("DELETE_EQUIPMENT | %s | %s", removed.id, removed.name);
    printf("Equipment record deleted.\n");
    printf("Historical transactions have been preserved.\n");
}


/* =========================================
          STUDENT MANAGEMENT
========================================= */

int readAge(const char *prompt, int *age) {
    char buffer[20];
    char *end;
    getInput(prompt, buffer, sizeof(buffer));
    long value = strtol(buffer, &end, 10);
    if (buffer[0] == '\0' || *end != '\0' || value < 10 || value > 100) {
        printf("Invalid age (must be 10 to 100).\n");
        return 0;
    }
    *age = (int)value;
    return 1;
}

int registerStudent(const char *scannedID) {
    if (!reserveStudents(studentCount + 1)) {
        printf("Out of memory. Cannot register more students.\n");
        return 0;
    }

    Student s = {0};
    copyText(s.studentNo, sizeof(s.studentNo), scannedID);

    printf("\n========================================\n");
    printf("             REGISTER STUDENT\n");
    printf("========================================\n");
    printf("Student No.: %s\n", s.studentNo);

    if (!readRequiredField("Name: ", s.name, sizeof(s.name))) return 0;
    if (!readRequiredField("Program: ", s.program, sizeof(s.program))) return 0;
    if (!readRequiredField("Year Level: ", s.yearLevel, sizeof(s.yearLevel))) return 0;
    if (!readAge("Age: ", &s.age)) return 0;
    if (!readRequiredField("Gender: ", s.gender, sizeof(s.gender))) return 0;

    students[studentCount++] = s;
    if (!saveStudents()) {
        studentCount--;
        printf("Registration FAILED. Nothing was saved.\n");
        return 0;
    }

    logAction("REGISTER_STUDENT | %s | %s", s.studentNo, s.name);
    printf("\nStudent successfully registered!\n");
    return 1;
}

/* Reads a scanned student number; offers registration if unknown. */
int identifyStudent(void) {
    char studentNo[100];

    printf("\nScan the student's ID using your scanner.\n");
    printf("The scanner should type the student number and send ENTER.\n");
    getInput("Scanned Student No.: ", studentNo, sizeof(studentNo));
    sanitizeField(studentNo);

    if (studentNo[0] == '\0') {
        printf("Invalid student number.\n");
        return -1;
    }
    if (strlen(studentNo) >= sizeof(students[0].studentNo)) {
        printf("Student number is too long (maximum %d characters).\n",
               (int)sizeof(students[0].studentNo) - 1);
        return -1;
    }

    int index = findStudent(studentNo);
    if (index == -1) {
        printf("\nStudent is not registered.\n");
        if (askYesNo("Register this student now?")) {
            if (registerStudent(studentNo)) {
                index = findStudent(studentNo);
            }
        }
    } else {
        printf("\nStudent found!\n");
        displayStudentDetails(index);
    }
    return index;
}

void updateStudent(void) {
    char studentNo[100];
    char value[TEXT_SIZE];

    printf("\n========================================\n");
    printf("         UPDATE STUDENT INFORMATION\n");
    printf("========================================\n");

    getInput("Enter Student No.: ", studentNo, sizeof(studentNo));
    int index = findStudent(studentNo);
    if (index == -1) {
        printf("Student not found.\n");
        return;
    }

    displayStudentDetails(index);
    printf("\n[1] Name\n[2] Program\n[3] Year Level\n[4] Age\n[5] Gender\n[6] Back\n");

    int choice = getChoice();
    Student backup = students[index];

    switch (choice) {
        case 1:
            if (!readRequiredField("New Name: ", value, sizeof(students[index].name))) return;
            copyText(students[index].name, sizeof(students[index].name), value);
            break;
        case 2:
            if (!readRequiredField("New Program: ", value, sizeof(students[index].program))) return;
            copyText(students[index].program, sizeof(students[index].program), value);
            break;
        case 3:
            if (!readRequiredField("New Year Level: ", value, sizeof(students[index].yearLevel))) return;
            copyText(students[index].yearLevel, sizeof(students[index].yearLevel), value);
            break;
        case 4:
            if (!readAge("New Age: ", &students[index].age)) return;
            break;
        case 5:
            if (!readRequiredField("New Gender: ", value, sizeof(students[index].gender))) return;
            copyText(students[index].gender, sizeof(students[index].gender), value);
            break;
        case 6:
            return;
        default:
            printf("Invalid choice.\n");
            return;
    }

    if (!saveStudents()) {
        students[index] = backup;
        printf("Update FAILED. Nothing was changed.\n");
        return;
    }
    logAction("UPDATE_STUDENT | %s | option %d", students[index].studentNo, choice);
    printf("\nStudent information successfully updated!\n");
}

void searchStudents(void) {
    char search[TEXT_SIZE];
    int found = 0;

    getInput("Enter student number or part of the name: ", search, sizeof(search));
    if (search[0] == '\0') {
        printf("Nothing to search for.\n");
        return;
    }

    for (int i = 0; i < studentCount; i++) {
        if (containsIgnoreCase(students[i].name, search) ||
            containsIgnoreCase(students[i].studentNo, search)) {
            displayStudentDetails(i);
            found++;
        }
    }
    if (!found) printf("No matching student found.\n");
}

void listStudents(void) {
    printf("\n===============================================================================================\n");
    printf("                                        STUDENT RECORDS\n");
    printf("===============================================================================================\n");

    if (studentCount == 0) {
        printf("No students registered.\n");
        return;
    }

    /* Sort an index list alphabetically without changing stored records. */
    int *sorted = malloc((size_t)studentCount * sizeof(int));
    if (sorted == NULL) {
        printf("Out of memory.\n");
        return;
    }

    for (int i = 0; i < studentCount; i++) sorted[i] = i;
    for (int i = 1; i < studentCount; i++) {
        int current = sorted[i];
        int j = i - 1;
        while (j >= 0 && compareIgnoreCase(students[sorted[j]].name, students[current].name) > 0) {
            sorted[j + 1] = sorted[j];
            j--;
        }
        sorted[j + 1] = current;
    }

    printf("%-15s | %-28s | %-28s | %-12s | %s\n",
           "STUDENT NO.", "NAME", "PROGRAM", "YEAR LEVEL", "ON LOAN");
    printf("-----------------------------------------------------------------------------------------------\n");

    for (int i = 0; i < studentCount; i++) {
        int s = sorted[i];
        printf("%-15.15s | %-28.28s | %-28.28s | %-12.12s | %d\n",
               students[s].studentNo, students[s].name, students[s].program,
               students[s].yearLevel, countStudentTransactions(students[s].studentNo, "Borrowed"));
    }

    printf("-----------------------------------------------------------------------------------------------\n");
    printf("Total Registered Students: %d\n", studentCount);
    free(sorted);
}

void studentMenu(void) {
    int choice;
    do {
        printf("\n========================================\n");
        printf("            STUDENT RECORDS\n");
        printf("========================================\n");
        printf("[1] View All Students (Alphabetical)\n");
        printf("[2] Search Student\n");
        printf("[3] Update Student Information\n");
        printf("[4] Back to Main Menu\n");

        choice = getChoice();
        switch (choice) {
            case 1: listStudents(); pauseScreen(); break;
            case 2: searchStudents(); pauseScreen(); break;
            case 3: updateStudent(); pauseScreen(); break;
            case 4: break;
            default:
                printf("Invalid choice. Please try again.\n");
                pauseScreen();
        }
    } while (choice != 4 && !inputClosed);
}

/* =========================================
          BORROW EQUIPMENT
========================================= */

/* Strict borrowing rules. Returns 1 only if the student may borrow. */
int checkBorrowEligibility(int studentIndex) {
    const char *studentNo = students[studentIndex].studentNo;
    int ok = 1;
    int lost = countStudentTransactions(studentNo, "Lost");
    int overdue = countStudentOverdue(studentNo);
    int active = countStudentTransactions(studentNo, "Borrowed");

    if (lost > 0) {
        printf("\nBORROWING BLOCKED: %d unresolved lost item(s). Settle with the administrator first.\n", lost);
        ok = 0;
    }
    if (overdue > 0) {
        printf("\nBORROWING BLOCKED: %d overdue item(s). Return them first:\n", overdue);
        for (int i = 0; i < transactionCount; i++) {
            if (strcmp(transactions[i].studentNo, studentNo) == 0 && isOverdue(&transactions[i])) {
                printf("  %s (due %s, %d day(s) overdue)\n",
                       transactions[i].equipmentID, transactions[i].dueAt, daysOverdue(&transactions[i]));
            }
        }
        ok = 0;
    }
    if (active >= MAX_ITEMS_PER_STUDENT) {
        printf("\nBORROWING BLOCKED: limit of %d item(s) at a time reached.\n", MAX_ITEMS_PER_STUDENT);
        ok = 0;
    }
    return ok;
}

void borrowEquipment(void) {
    printf("\n========================================\n");
    printf("              BORROW EQUIPMENT\n");
    printf("========================================\n");
    printf("Rules: up to %d item(s) per student, %d-day loan.\n", MAX_ITEMS_PER_STUDENT, LOAN_DAYS);

    int studentIndex = identifyStudent();
    if (studentIndex == -1) {
        printf("Unable to identify student.\n");
        return;
    }
    if (!checkBorrowEligibility(studentIndex)) return;

    int borrowedSomething = 0;
    while (!inputClosed) {
        const char *studentNo = students[studentIndex].studentNo;
        int active = countStudentTransactions(studentNo, "Borrowed");
        if (active >= MAX_ITEMS_PER_STUDENT) {
            printf("\nThis student reached the limit of %d item(s).\n", MAX_ITEMS_PER_STUDENT);
            break;
        }

        char equipmentID[100];
        printf("\nScan equipment barcode. (%d of %d item(s) in use)\n", active, MAX_ITEMS_PER_STUDENT);
        printf("Enter X to finish borrowing.\n");
        getInput("Equipment ID: ", equipmentID, sizeof(equipmentID));

        if (isCancel(equipmentID)) break;
        if (equipmentID[0] == '\0') continue;

        int index = findEquipment(equipmentID);
        if (index == -1) {
            printf("Equipment not found.\n");
            continue;
        }
        if (strcmp(equipment[index].availability, "Available") != 0) {
            printf("Equipment is not available.\n");
            printf("Current availability: %s\n", equipment[index].availability);
            continue;
        }
        if (strcmp(equipment[index].condition, "Functional") != 0) {
            printf("Equipment is not functional and cannot be borrowed.\n");
            continue;
        }

        displayEquipmentDetails(index);
        if (!askYesNo("Confirm borrowing?")) continue;
        if (!reserveTransactions(transactionCount + 1)) {
            printf("Out of memory. Cannot record the transaction.\n");
            break;
        }

        Transaction t = {0};
        Equipment oldEquipment = equipment[index];
        char today[30];

        generateTransactionID(t.transactionID, sizeof(t.transactionID));
        copyText(t.studentNo, sizeof(t.studentNo), studentNo);
        copyText(t.equipmentID, sizeof(t.equipmentID), equipment[index].id);
        getCurrentDateTime(t.borrowedAt, sizeof(t.borrowedAt));
        getCurrentDate(today, sizeof(today));
        addDaysToDate(today, LOAN_DAYS, t.dueAt, sizeof(t.dueAt));
        copyText(t.returnedAt, sizeof(t.returnedAt), "-");
        copyText(t.returnCondition, sizeof(t.returnCondition), "Pending");
        copyText(t.status, sizeof(t.status), "Borrowed");
        copyText(t.remarks, sizeof(t.remarks), "-");

        transactions[transactionCount++] = t;
        copyText(equipment[index].availability, sizeof(equipment[index].availability), "Borrowed");
        copyText(equipment[index].borrowedBy, sizeof(equipment[index].borrowedBy), studentNo);

        if (!saveTransactions() || !saveEquipment()) {
            transactionCount--;
            equipment[index] = oldEquipment;
            printf("\nBorrowing FAILED. It was NOT recorded. Check the disk/folder permissions and try again.\n");
            continue;
        }

        logAction("BORROW | %s | %s | %s | due %s", t.transactionID, studentNo, t.equipmentID, t.dueAt);
        printf("\nBorrowing successful!\n");
        printf("Transaction ID: %s\n", t.transactionID);
        printf("Student: %s\n", students[studentIndex].name);
        printf("Equipment: %s\n", equipment[index].name);
        printf("Date/Time: %s\n", t.borrowedAt);
        printf("RETURN BY: %s\n", t.dueAt);
        borrowedSomething = 1;
    }

    if (borrowedSomething) {
        printf("\nBorrowing session completed.\n");
    } else {
        printf("\nNo equipment was borrowed.\n");
    }
}

/* =========================================
          RETURN EQUIPMENT
========================================= */

/* Records one return. Returns 1 only if it was saved. */
int completeReturn(int ti, int ei) {
    displayEquipmentDetails(ei);
    int late = 0;
    if (isOverdue(&transactions[ti])) {
        late = daysOverdue(&transactions[ti]);
        printf("\n*** This item is OVERDUE by %d day(s). ***\n", late);
    }

    printf("\nReturned Equipment Condition:\n");
    printf("[1] Functional\n");
    printf("[2] Damaged\n");
    int choice = getChoice();
    if (choice != 1 && choice != 2) {
        printf("Invalid choice. The return was not recorded.\n");
        return 0;
    }

    char damage[TEXT_SIZE] = "";
    char remarks[TEXT_SIZE] = "";
    if (choice == 2) {
        getInput("Describe the damage: ", damage, sizeof(damage));
        sanitizeField(damage);
        if (damage[0] == '\0') {
            copyText(damage, sizeof(damage), "No description given");
        }
        snprintf(remarks, sizeof(remarks), "Damage: %.130s", damage);
    }
    if (late > 0) {
        size_t len = strlen(remarks);
        snprintf(remarks + len, sizeof(remarks) - len, "%sReturned %d day(s) late", len ? "; " : "", late);
    }
    if (remarks[0] == '\0') copyText(remarks, sizeof(remarks), "-");

    Transaction oldTransaction = transactions[ti];
    Equipment oldEquipment = equipment[ei];

    getCurrentDateTime(transactions[ti].returnedAt, sizeof(transactions[ti].returnedAt));
    copyText(transactions[ti].status, sizeof(transactions[ti].status), "Returned");
    copyText(transactions[ti].remarks, sizeof(transactions[ti].remarks), remarks);

    if (choice == 1) {
        copyText(transactions[ti].returnCondition, sizeof(transactions[ti].returnCondition), "Functional");
        copyText(equipment[ei].condition, sizeof(equipment[ei].condition), "Functional");
        copyText(equipment[ei].availability, sizeof(equipment[ei].availability), "Available");
    } else {
        copyText(transactions[ti].returnCondition, sizeof(transactions[ti].returnCondition), "Damaged");
        copyText(equipment[ei].condition, sizeof(equipment[ei].condition), "Damaged");
        copyText(equipment[ei].availability, sizeof(equipment[ei].availability), "Under Maintenance");
    }
    copyText(equipment[ei].borrowedBy, sizeof(equipment[ei].borrowedBy), "-");

    if (!saveTransactions() || !saveEquipment()) {
        transactions[ti] = oldTransaction;
        equipment[ei] = oldEquipment;
        printf("\nReturn FAILED. It was NOT recorded. Check the disk/folder permissions and try again.\n");
        return 0;
    }

    logAction("RETURN | %s | %s | %s | %s%s",
              transactions[ti].transactionID, transactions[ti].studentNo,
              transactions[ti].equipmentID, transactions[ti].returnCondition,
              late > 0 ? " | LATE" : "");

    if (choice == 1) {
        printf("\nEquipment returned successfully!\nAvailability: Available\n");
    } else {
        printf("\nEquipment returned with damage!\nAvailability: Under Maintenance\n");
    }
    printf("Return Date/Time: %s\n", transactions[ti].returnedAt);
    return 1;
}

/* Return using the borrower's ID first. */
void returnEquipment(void) {
    printf("\n========================================\n");
    printf("              RETURN EQUIPMENT\n");
    printf("========================================\n");

    int studentIndex = identifyStudent();
    if (studentIndex == -1) {
        printf("Unable to identify student.\n");
        return;
    }

    int returnedSomething = 0;
    while (!inputClosed) {
        const char *studentNo = students[studentIndex].studentNo;
        int activeCount = 0;

        printf("\n========================================\n");
        printf("       CURRENTLY BORROWED EQUIPMENT\n");
        printf("========================================\n");

        for (int i = 0; i < transactionCount; i++) {
            if (strcmp(transactions[i].studentNo, studentNo) == 0 &&
                strcmp(transactions[i].status, "Borrowed") == 0) {
                int e = findEquipment(transactions[i].equipmentID);
                printf("%s - %s (due %s)%s\n",
                       transactions[i].equipmentID,
                       e != -1 ? equipment[e].name : "Unknown Equipment",
                       transactions[i].dueAt,
                       isOverdue(&transactions[i]) ? "  ** OVERDUE **" : "");
                activeCount++;
            }
        }

        if (activeCount == 0) {
            if (returnedSomething) {
                printf("\nAll borrowed equipment has been returned.\n");
            } else {
                printf("\nThis student has no borrowed equipment.\n");
            }
            break;
        }

        char id[100];
        printf("\nScan the equipment barcode to return it.\n");
        printf("Type X to finish the return session.\n");
        getInput("Equipment ID: ", id, sizeof(id));

        if (isCancel(id)) break;
        if (id[0] == '\0') {
            printf("Invalid Equipment ID.\n");
            continue;
        }

        int equipmentIndex = findEquipment(id);
        if (equipmentIndex == -1) {
            printf("Equipment record not found.\n");
            continue;
        }

        int transactionIndex = findActiveTransaction(studentNo, equipment[equipmentIndex].id);
        if (transactionIndex == -1) {
            printf("No active borrowing of this equipment by this student.\n");
            continue;
        }
        if (completeReturn(transactionIndex, equipmentIndex)) {
            returnedSomething = 1;
        }
    }

    if (returnedSomething) {
        printf("\n========================================\n");
        printf("       RETURN SESSION COMPLETED\n");
        printf("========================================\n");
    }
}

/* Return by scanning only the equipment (e.g. borrower forgot the ID). */
void returnByEquipment(void) {
    printf("\n========================================\n");
    printf("     RETURN BY SCANNING EQUIPMENT ONLY\n");
    printf("========================================\n");
    printf("The system finds the borrower automatically.\n");

    while (!inputClosed) {
        char id[100];
        printf("\nScan the equipment barcode. Type X to finish.\n");
        getInput("Equipment ID: ", id, sizeof(id));

        if (isCancel(id)) break;
        if (id[0] == '\0') continue;

        int equipmentIndex = findEquipment(id);
        if (equipmentIndex == -1) {
            printf("Equipment record not found.\n");
            continue;
        }

        int transactionIndex = findTransactionByEquipment(equipment[equipmentIndex].id, "Borrowed");
        if (transactionIndex == -1) {
            if (strcmp(equipment[equipmentIndex].availability, "Lost") == 0) {
                printf("This item is marked LOST. Use 'Recover Lost Equipment'.\n");
            } else {
                printf("This equipment is not currently borrowed.\n");
            }
            continue;
        }
        completeReturn(transactionIndex, equipmentIndex);
    }
}

/* =========================================
        LOST EQUIPMENT HANDLING
========================================= */

void reportLostEquipment(void) {
    char id[100];

    printf("\n========================================\n");
    printf("         REPORT LOST EQUIPMENT\n");
    printf("========================================\n");

    getInput("Enter Equipment ID: ", id, sizeof(id));
    int ei = findEquipment(id);
    if (ei == -1) {
        printf("Equipment not found.\n");
        return;
    }

    int ti = findTransactionByEquipment(equipment[ei].id, "Borrowed");
    if (ti == -1) {
        printf("This equipment is not currently borrowed, so it cannot be reported lost by a borrower.\n");
        return;
    }

    displayEquipmentDetails(ei);
    if (!askYesNo("Mark this equipment as LOST? The borrower will be blocked from borrowing until it is settled.")) {
        printf("Cancelled.\n");
        return;
    }

    char today[30];
    char remarks[TEXT_SIZE];
    Transaction oldTransaction = transactions[ti];
    Equipment oldEquipment = equipment[ei];

    getCurrentDate(today, sizeof(today));
    snprintf(remarks, sizeof(remarks), "Reported lost on %s", today);

    copyText(transactions[ti].status, sizeof(transactions[ti].status), "Lost");
    copyText(transactions[ti].returnCondition, sizeof(transactions[ti].returnCondition), "Lost");
    copyText(transactions[ti].remarks, sizeof(transactions[ti].remarks), remarks);
    copyText(equipment[ei].availability, sizeof(equipment[ei].availability), "Lost");

    if (!saveTransactions() || !saveEquipment()) {
        transactions[ti] = oldTransaction;
        equipment[ei] = oldEquipment;
        printf("FAILED. Nothing was changed.\n");
        return;
    }

    logAction("LOST | %s | %s | %s", transactions[ti].transactionID, transactions[ti].studentNo, transactions[ti].equipmentID);
    printf("\nEquipment marked as LOST. Responsible student: %s\n", transactions[ti].studentNo);
}

void recoverLostEquipment(void) {
    char id[100];

    printf("\n========================================\n");
    printf("         RECOVER LOST EQUIPMENT\n");
    printf("========================================\n");

    getInput("Enter Equipment ID: ", id, sizeof(id));
    int ei = findEquipment(id);
    if (ei == -1) {
        printf("Equipment not found.\n");
        return;
    }

    int ti = findTransactionByEquipment(equipment[ei].id, "Lost");
    if (ti == -1 || strcmp(equipment[ei].availability, "Lost") != 0) {
        printf("This equipment is not marked as lost.\n");
        return;
    }

    displayEquipmentDetails(ei);
    printf("\nCondition of the recovered equipment:\n[1] Functional\n[2] Damaged\n");
    int choice = getChoice();
    if (choice != 1 && choice != 2) {
        printf("Invalid choice. Cancelled.\n");
        return;
    }

    Transaction oldTransaction = transactions[ti];
    Equipment oldEquipment = equipment[ei];
    const char *condition = choice == 1 ? "Functional" : "Damaged";

    getCurrentDateTime(transactions[ti].returnedAt, sizeof(transactions[ti].returnedAt));
    copyText(transactions[ti].status, sizeof(transactions[ti].status), "Returned");
    copyText(transactions[ti].returnCondition, sizeof(transactions[ti].returnCondition), condition);
    copyText(transactions[ti].remarks, sizeof(transactions[ti].remarks), "Recovered after being reported lost");

    copyText(equipment[ei].condition, sizeof(equipment[ei].condition), condition);
    copyText(equipment[ei].availability, sizeof(equipment[ei].availability), choice == 1 ? "Available" : "Under Maintenance");
    copyText(equipment[ei].borrowedBy, sizeof(equipment[ei].borrowedBy), "-");

    if (!saveTransactions() || !saveEquipment()) {
        transactions[ti] = oldTransaction;
        equipment[ei] = oldEquipment;
        printf("FAILED. Nothing was changed.\n");
        return;
    }

    logAction("RECOVERED | %s | %s | %s", transactions[ti].transactionID, transactions[ti].studentNo, transactions[ti].equipmentID);
    printf("\nEquipment recovered. The borrower is no longer blocked by this item.\n");
}

/* =========================================
          REPORTS AND HISTORY
========================================= */

void getNames(const Transaction *t, char *studentName, int studentSize,
              char *equipmentName, int equipmentSize) {
    int s = findStudent(t->studentNo);
    int e = findEquipment(t->equipmentID);

    if (s != -1) {
        copyText(studentName, studentSize, students[s].name);
    } else {
        copyText(studentName, studentSize, "Student not found");
    }
    if (e != -1) {
        copyText(equipmentName, equipmentSize, equipment[e].name);
    } else {
        snprintf(equipmentName, equipmentSize, "%s (deleted)", t->equipmentID);
    }
}

/* mode 0 = currently borrowed, 1 = overdue only, 2 = lost (unresolved) */
void printLoanReport(int mode) {
    const char *titles[] = { "CURRENTLY BORROWED EQUIPMENT",
                             "OVERDUE EQUIPMENT",
                             "LOST EQUIPMENT (UNRESOLVED)" };
    int found = 0;

    printf("\n==================================================================================================================\n");
    printf("  %s\n", titles[mode]);
    printf("==================================================================================================================\n");
    printf("%-9s | %-12s | %-16s | %-9s | %-18s | %-19s | %-10s | %s\n",
           "TRANS.", "STUDENT NO.", "STUDENT", "EQ. ID", "EQUIPMENT",
           "BORROWED AT", "DUE", "STATUS");
    printf("------------------------------------------------------------------------------------------------------------------\n");

    for (int i = 0; i < transactionCount; i++) {
        const char *status = transactions[i].status;
        int overdue = isOverdue(&transactions[i]);

        if (mode == 0 && strcmp(status, "Borrowed") != 0) continue;
        if (mode == 1 && !overdue) continue;
        if (mode == 2 && strcmp(status, "Lost") != 0) continue;

        char studentName[TEXT_SIZE];
        char equipmentName[TEXT_SIZE];
        char flag[40];

        getNames(&transactions[i], studentName, sizeof(studentName), equipmentName, sizeof(equipmentName));

        if (strcmp(status, "Lost") == 0) {
            copyText(flag, sizeof(flag), "LOST");
        } else if (overdue) {
            snprintf(flag, sizeof(flag), "OVERDUE %dd", daysOverdue(&transactions[i]));
        } else {
            copyText(flag, sizeof(flag), "On loan");
        }

        printf("%-9.9s | %-12.12s | %-16.16s | %-9.9s | %-18.18s | %-19.19s | %-10.10s | %s\n",
               transactions[i].transactionID, transactions[i].studentNo,
               studentName, transactions[i].equipmentID, equipmentName,
               transactions[i].borrowedAt, transactions[i].dueAt, flag);
        found++;
    }

    if (found == 0) {
        printf("Nothing to show.\n");
    } else {
        printf("------------------------------------------------------------------------------------------------------------------\n");
        printf("Total: %d\n", found);
    }
}

void reportsMenu(void) {
    int choice;
    do {
        printf("\n========================================\n");
        printf("                REPORTS\n");
        printf("========================================\n");
        printf("[1] Currently Borrowed Equipment\n");
        printf("[2] Overdue Equipment\n");
        printf("[3] Lost Equipment (Unresolved)\n");
        printf("[4] Back to Main Menu\n");

        choice = getChoice();
        switch (choice) {
            case 1: printLoanReport(0); pauseScreen(); break;
            case 2: printLoanReport(1); pauseScreen(); break;
            case 3: printLoanReport(2); pauseScreen(); break;
            case 4: break;
            default:
                printf("Invalid choice. Please try again.\n");
                pauseScreen();
        }
    } while (choice != 4 && !inputClosed);
}

void borrowingHistory(void) {
    char filter[100] = "";
    int mode;

    printf("\n========================================\n");
    printf("            BORROWING HISTORY\n");
    printf("========================================\n");
    printf("[1] All transactions\n");
    printf("[2] Of one student\n");
    printf("[3] Of one equipment\n");

    mode = getChoice();
    if (mode < 1 || mode > 3) {
        printf("Invalid choice.\n");
        return;
    }

    if (mode == 2) getInput("Student No.: ", filter, sizeof(filter));
    if (mode == 3) getInput("Equipment ID: ", filter, sizeof(filter));
    if (mode != 1 && filter[0] == '\0') {
        printf("Nothing to search for.\n");
        return;
    }

    printf("\n===================================================================================================================================\n");
    printf("                                                       BORROWING HISTORY\n");
    printf("===================================================================================================================================\n");
    printf("%-9s | %-12s | %-14s | %-16s | %-8s | %-19s | %-10s | %-19s | %-10s\n",
           "TRANS.", "STUDENT NO.", "STUDENT", "EQUIPMENT", "STATUS",
           "BORROWED AT", "DUE", "RETURNED AT", "CONDITION");
    printf("-----------------------------------------------------------------------------------------------------------------------------------\n");

    int shown = 0;
    for (int i = 0; i < transactionCount; i++) {
        if (mode == 2 && compareIgnoreCase(transactions[i].studentNo, filter) != 0) continue;
        if (mode == 3 && compareIgnoreCase(transactions[i].equipmentID, filter) != 0) continue;

        char studentName[TEXT_SIZE];
        char equipmentName[TEXT_SIZE];
        getNames(&transactions[i], studentName, sizeof(studentName), equipmentName, sizeof(equipmentName));

        printf("%-9.9s | %-12.12s | %-14.14s | %-16.16s | %-8.8s | %-19.19s | %-10.10s | %-19.19s | %-10.10s\n",
               transactions[i].transactionID, transactions[i].studentNo,
               studentName, equipmentName, transactions[i].status,
               transactions[i].borrowedAt, transactions[i].dueAt,
               transactions[i].returnedAt, transactions[i].returnCondition);

        if (strcmp(transactions[i].remarks, "-") != 0 && transactions[i].remarks[0] != '\0') {
            printf("            Remarks: %s\n", transactions[i].remarks);
        }
        shown++;
    }

    if (shown == 0) {
        printf("No matching transactions.\n");
    } else {
        printf("-----------------------------------------------------------------------------------------------------------------------------------\n");
        printf("Transactions shown: %d (of %d total)\n", shown, transactionCount);
    }
}

/* =========================================
          BORROW / RETURN MENU
========================================= */

void borrowingMenu(void) {
    int choice;
    do {
        printf("\n========================================\n");
        printf("        BORROW / RETURN EQUIPMENT\n");
        printf("========================================\n");
        printf("[1] Borrow Equipment\n");
        printf("[2] Return Equipment (scan student ID first)\n");
        printf("[3] Return Equipment (scan equipment only)\n");
        printf("[4] Report Lost Equipment\n");
        printf("[5] Recover Lost Equipment\n");
        printf("[6] Back to Main Menu\n");

        choice = getChoice();
        switch (choice) {
            case 1: borrowEquipment(); pauseScreen(); break;
            case 2: returnEquipment(); pauseScreen(); break;
            case 3: returnByEquipment(); pauseScreen(); break;
            case 4: reportLostEquipment(); pauseScreen(); break;
            case 5: recoverLostEquipment(); pauseScreen(); break;
            case 6: break;
            default:
                printf("Invalid choice. Please try again.\n");
                pauseScreen();
        }
    } while (choice != 6 && !inputClosed);
}

/* =========================================
          DATA INTEGRITY CHECK
========================================= */

/*
   The transaction list is the source of truth. At startup the equipment
   status is checked against it, and any mismatch (for example after a
   power cut between two file writes) is repaired and logged.
*/
void verifyIntegrity(void) {
    int repairs = 0;

    for (int i = 0; i < transactionCount; i++) {
        int e = findEquipment(transactions[i].equipmentID);
        if (e == -1) continue;

        if (strcmp(transactions[i].status, "Borrowed") == 0) {
            if (strcmp(equipment[e].availability, "Borrowed") != 0 ||
                strcmp(equipment[e].borrowedBy, transactions[i].studentNo) != 0) {
                copyText(equipment[e].availability, sizeof(equipment[e].availability), "Borrowed");
                copyText(equipment[e].borrowedBy, sizeof(equipment[e].borrowedBy), transactions[i].studentNo);
                repairs++;
                logAction("INTEGRITY_REPAIR | %s set to Borrowed by %s", equipment[e].id, transactions[i].studentNo);
            }
        } else if (strcmp(transactions[i].status, "Lost") == 0) {
            if (strcmp(equipment[e].availability, "Lost") != 0) {
                copyText(equipment[e].availability, sizeof(equipment[e].availability), "Lost");
                copyText(equipment[e].borrowedBy, sizeof(equipment[e].borrowedBy), transactions[i].studentNo);
                repairs++;
                logAction("INTEGRITY_REPAIR | %s set to Lost", equipment[e].id);
            }
        }
    }

    for (int e = 0; e < equipmentCount; e++) {
        if (strcmp(equipment[e].availability, "Borrowed") != 0) continue;
        if (findTransactionByEquipment(equipment[e].id, "Borrowed") == -1) {
            int functional = strcmp(equipment[e].condition, "Functional") == 0;
            copyText(equipment[e].availability, sizeof(equipment[e].availability), functional ? "Available" : "Under Maintenance");
            copyText(equipment[e].borrowedBy, sizeof(equipment[e].borrowedBy), "-");
            repairs++;
            logAction("INTEGRITY_REPAIR | %s had no active loan, released", equipment[e].id);
        }
    }

    if (repairs > 0) {
        printf("Integrity check: %d inconsistent record(s) repaired.\n", repairs);
        saveEquipment();
    }
}

/* =========================================
          ADMIN ACCOUNT AND LOGIN
========================================= */

char adminUser[80] = "";
char adminSalt[40] = "";
char adminHash[40] = "";

/*
   Iterated, salted FNV-1a hash. This keeps the password out of the source
   code and out of the file in readable form. It is NOT as strong as bcrypt
   or Argon2, which need an extra library; it is a sensible level for a
   school project.
*/
void hashPassword(const char *salt, const char *password, char *hex, int size) {
    uint64_t h = 1469598103934665603ULL;
    for (int round = 0; round < PASSWORD_ROUNDS; round++) {
        for (const char *p = salt; *p; p++) {
            h ^= (unsigned char)*p;
            h *= 1099511628211ULL;
        }
        for (const char *p = password; *p; p++) {
            h ^= (unsigned char)*p;
            h *= 1099511628211ULL;
        }
        h ^= (uint64_t)round;
        h *= 1099511628211ULL;
    }
    snprintf(hex, size, "%016llx", (unsigned long long)h);
}

void makeSalt(char *buffer, int size) {
    snprintf(buffer, size, "%08x%08x",
             (unsigned)rand() ^ (unsigned)time(NULL),
             (unsigned)rand() ^ (unsigned)clock());
}

int loadAdmin(void) {
    FILE *file = fopen(ADMIN_FILE, "r");
    char line[LINE_SIZE];
    char *f[5];

    if (file == NULL) return 0;
    if (fgets(line, sizeof(line), file) == NULL) {
        fclose(file);
        return 0;
    }
    fclose(file);

    if (splitFields(line, f, 5) != 3) return 0;
    copyText(adminUser, sizeof(adminUser), f[0]);
    copyText(adminSalt, sizeof(adminSalt), f[1]);
    copyText(adminHash, sizeof(adminHash), f[2]);
    return adminUser[0] && adminSalt[0] && adminHash[0];
}

int saveAdmin(void) {
    char tmp[260];
    FILE *file = beginSave(ADMIN_FILE, tmp, sizeof(tmp));
    if (file == NULL) {
        printf("ERROR: Unable to write the admin file.\n");
        return 0;
    }
    fprintf(file, "%s|%s|%s\n", adminUser, adminSalt, adminHash);
    if (!finishSave(file, tmp, ADMIN_FILE)) {
        printf("ERROR: The admin file could not be saved.\n");
        return 0;
    }
    return 1;
}

void getPasswordInput(const char *prompt, char *password, int size) {
    int index = 0;
    printf("%s", prompt);
    fflush(stdout);

#ifdef _WIN32
    int ch;
    /* _getch() reads keys without displaying the actual password. */
    while ((ch = _getch()) != EOF) {
        if (ch == '\r' || ch == '\n') break;
        /* Ignore special keys such as arrows and function keys. */
        if (ch == 0 || ch == 224) {
            (void)_getch();
            continue;
        }
        if (ch == 8) {
            if (index > 0) {
                index--;
                printf("\b \b");
                fflush(stdout);
            }
            continue;
        }
        if (ch >= 32 && ch <= 126 && index < size - 1) {
            password[index++] = (char)ch;
            printf("*");
            fflush(stdout);
        }
    }
    password[index] = '\0';
    printf("\n");
#else
    struct termios oldSettings, newSettings;
    int hasTerminal = (tcgetattr(STDIN_FILENO, &oldSettings) == 0);
    if (hasTerminal) {
        newSettings = oldSettings;
        newSettings.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSANOW, &newSettings);
    }
    if (fgets(password, size, stdin) == NULL) {
        password[0] = '\0';
        inputClosed = 1;
    } else {
        if (strchr(password, '\n') == NULL) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) { }
        }
        trimNewline(password);
    }
    if (hasTerminal) tcsetattr(STDIN_FILENO, TCSANOW, &oldSettings);
    printf("\n");
    (void)index;
#endif
}

/* Asks for a new password twice. Returns 1 and fills 'password' on success. */
int askNewPassword(char *password, int size) {
    char confirm[80];
    while (!inputClosed) {
        getPasswordInput("New password: ", password, size);
        if ((int)strlen(password) < MIN_PASSWORD_LENGTH) {
            printf("Password must be at least %d characters.\n", MIN_PASSWORD_LENGTH);
            continue;
        }
        getPasswordInput("Confirm password: ", confirm, sizeof(confirm));
        if (strcmp(password, confirm) != 0) {
            printf("Passwords do not match. Try again.\n");
            continue;
        }
        return 1;
    }
    return 0;
}

int createAdminAccount(void) {
    char password[80];

    printf("========================================\n");
    printf("     FIRST-TIME SETUP: ADMIN ACCOUNT\n");
    printf("========================================\n");
    printf("No administrator account exists yet. Create one now.\n\n");

    while (!inputClosed) {
        if (readRequiredField("Choose a username: ", adminUser, sizeof(adminUser))) {
            break;
        }
    }
    if (inputClosed) return 0;
    if (!askNewPassword(password, sizeof(password))) return 0;

    makeSalt(adminSalt, sizeof(adminSalt));
    hashPassword(adminSalt, password, adminHash, sizeof(adminHash));
    if (!saveAdmin()) return 0;

    copyText(currentAdmin, sizeof(currentAdmin), adminUser);
    logAction("ADMIN_CREATED | %s", adminUser);
    printf("\nAdmin account created.\n");
    return 1;
}

int login(void) {
    char username[80];
    char password[80];
    char hex[40];

    if (!loadAdmin()) {
        return createAdminAccount();
    }

    printf("========================================\n");
    printf("       EQUIPMENT SYSTEM LOGIN\n");
    printf("========================================\n");

    for (int attempt = 1; attempt <= MAX_LOGIN_ATTEMPTS; attempt++) {
        getInput("Username: ", username, sizeof(username));
        getPasswordInput("Password: ", password, sizeof(password));
        if (inputClosed) return 0;

        hashPassword(adminSalt, password, hex, sizeof(hex));
        if (strcmp(username, adminUser) == 0 && strcmp(hex, adminHash) == 0) {
            copyText(currentAdmin, sizeof(currentAdmin), adminUser);
            logAction("LOGIN_OK");
            printf("\nLogin successful. Welcome!\n");
            return 1;
        }
        logAction("LOGIN_FAILED | username '%.40s'", username);
        printf("\nIncorrect username or password. Attempts remaining: %d\n", MAX_LOGIN_ATTEMPTS - attempt);
    }

    printf("\nMaximum login attempts reached. Exiting...\n");
    return 0;
}

void changePassword(void) {
    char current[80];
    char password[80];
    char hex[40];

    printf("\n========================================\n");
    printf("            CHANGE PASSWORD\n");
    printf("========================================\n");

    getPasswordInput("Current password: ", current, sizeof(current));
    hashPassword(adminSalt, current, hex, sizeof(hex));

    if (strcmp(hex, adminHash) != 0) {
        printf("Incorrect current password.\n");
        logAction("PASSWORD_CHANGE_FAILED");
        return;
    }
    if (!askNewPassword(password, sizeof(password))) return;

    char oldSalt[40], oldHash[40];
    copyText(oldSalt, sizeof(oldSalt), adminSalt);
    copyText(oldHash, sizeof(oldHash), adminHash);

    makeSalt(adminSalt, sizeof(adminSalt));
    hashPassword(adminSalt, password, adminHash, sizeof(adminHash));

    if (!saveAdmin()) {
        copyText(adminSalt, sizeof(adminSalt), oldSalt);
        copyText(adminHash, sizeof(adminHash), oldHash);
        printf("Password was NOT changed.\n");
        return;
    }
    logAction("PASSWORD_CHANGED");
    printf("Password changed successfully.\n");
}

/* =========================================
        SINGLE-COMPUTER SAFETY LOCK
========================================= */

/*
   The data files are plain text, so two copies of the program using the
   same files at once could overwrite each other. A lock file warns about it.
*/
int acquireLock(void) {
    if (access(LOCK_FILE, F_OK) == 0) {
        printf("\nWARNING: another session may already be open, or the program\n");
        printf("was closed improperly last time (file '%s' exists).\n", LOCK_FILE);
        printf("Two sessions using the same data can overwrite each other.\n");
        if (!askYesNo("Continue anyway?")) return 0;
    }

    FILE *file = fopen(LOCK_FILE, "w");
    if (file != NULL) {
        fprintf(file, "%s\n", currentAdmin);
        fclose(file);
        lockHeld = 1;
    }
    return 1;
}

void releaseLock(void) {
    if (lockHeld) {
        remove(LOCK_FILE);
        lockHeld = 0;
    }
}

/* =========================================
                MAIN MENU
========================================= */

void displayMenu(void) {
    printf("\n================================================\n");
    printf("       EQUIPMENT IDENTIFICATION SYSTEM\n");
    printf("================================================\n");
    printf("[1]  Register New Equipment\n");
    printf("[2]  Generate Barcode\n");
    printf("[3]  Print Barcode\n");
    printf("[4]  View Equipment Records\n");
    printf("[5]  Search Equipment\n");
    printf("[6]  Update Equipment Information\n");
    printf("[7]  Delete Equipment Record\n");
    printf("[8]  Borrow / Return Equipment\n");
    printf("[9]  Borrowing History\n");
    printf("[10] Reports (Borrowed / Overdue / Lost)\n");
    printf("[11] Student Records\n");
    printf("[12] Audit Log\n");
    printf("[13] Change Password\n");
    printf("[14] Exit\n");
    printf("================================================\n");
}

void freeAll(void) {
    free(equipment);
    free(students);
    free(transactions);
    equipment = NULL;
    students = NULL;
    transactions = NULL;
}

/* =========================================
                  MAIN
========================================= */

int main(void) {
    srand((unsigned)time(NULL) ^ (unsigned)clock());
    initializeFolders();

    if (!login()) return 1;
    if (!acquireLock()) return 1;

    backupDataFiles();
    loadEquipment();
    loadStudents();
    loadTransactions();
    verifyIntegrity();
    logAction("SESSION_START");

    int choice;
    do {
        int showPause = 1;
        clearScreen();
        displayMenu();
        choice = getChoice();

        switch (choice) {
            case 1:  registerEquipment();    break;
            case 2:  generateBarcodesMenu(); break;
            case 3:  printBarcodesMenu();    break;
            case 4:  viewEquipmentRecords(); break;
            case 5:  searchEquipment();      break;
            case 6:  updateEquipment();      break;
            case 7:  deleteEquipment();      break;
            case 8:  borrowingMenu();        showPause = 0; break;
            case 9:  borrowingHistory();     break;
            case 10: reportsMenu();          showPause = 0; break;
            case 11: studentMenu();          showPause = 0; break;
            case 12: viewAuditLog();         break;
            case 13: changePassword();       break;
            case 14:
                printf("\nExiting Equipment Identification System...\n");
                printf("Thank you for using the system!\n");
                showPause = 0;
                break;
            default:
                printf("\nInvalid choice. Please try again.\n");
        }

        if (showPause && choice != 14 && !inputClosed) {
            pauseScreen();
        }
    } while (choice != 14 && !inputClosed);

    logAction("SESSION_END");
    releaseLock();
    freeAll();
    return 0;
}