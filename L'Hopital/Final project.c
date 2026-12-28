#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <windows.h>
#include <mysql.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <ctype.h>

/* Windows libraries needed by the GUI */
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

#define MAX_ITEMS 200     /* most doctors or patients kept in memory */
#define FIELDS    6       /* input boxes in the window */
#define ACTIONS    8      /* menu options a to h */
#define TEXT_LEN  151
#define SQL_LEN   2000
#define DIRECTOR_PASSWORD "director123"   /* change this */
#define OUT_LEN   30000

#define ID_MENU   100     /* menu buttons are 100..106 */
#define ID_SUBMIT 200

/* ---------------- Structs ---------------- */
typedef struct {
    int id;
    char name[201];
    char speciality[101];
    int quota;
} Doctor;

typedef struct {
    int id;
    char name[201];
    int age;
    char gender[7];
} Patient;

/* ---------------- Global data (no malloc) ---------------- */
static MYSQL* conn;
static Doctor doctors[MAX_ITEMS];
static Patient patients[MAX_ITEMS];
static char output[OUT_LEN];
static HWND labels[FIELDS], boxes[FIELDS], outBox, title;
static int action = 0;

static const char* menuText[ACTIONS] = {
    "a. Register new doctor", "b. Register new patient", "c. Book an appointment",
    "d. Cancel an appointment", "e. Register doctor's report",
    "f. View a patient record", "g. View a doctor record" ,"h. List all patients"
};

/* 2D array: one row per menu option, one column per input box */
static const char* fieldText[ACTIONS][FIELDS] = {
    {"Doctor ID (empty = auto)", "Name", "Speciality", "Patient quota per day",
     "Password"},
    {"Patient ID (empty = auto)", "Name", "Age", "Gender (Male/Female)"},
    {"Speciality", "Date (YYYY-MM-DD)", "Time (HH:MM)", "Patient ID", "Doctor ID (empty = show list)"},
    {"Appointment ID"},
    {"Appointment ID", "Diagnosis", "Recovery plan", "Injury / condition", "Complaint",
     "Started at (YYYY-MM-DD HH:MM)"},
    {"Patient ID", "Your Doctor ID (empty = director)", "Password"},
    {"Doctor ID", "Password (doctor or director)"},
    {NULL}
};

/* ---------------- Output helpers ---------------- */
static void print(const char* format, ...)
{
    size_t used = strlen(output);
    va_list args;
    va_start(args, format);
    vsnprintf(output + used, OUT_LEN - used, format, args);
    va_end(args);
}

/* ---------------- String helpers ---------------- */
static int isNumber(const char* s)
{
    if (*s == '\0' || strlen(s) > 9) return 0;
    for (; *s != '\0'; s++)              /* walk the string with a pointer */
        if (!isdigit((unsigned char)*s)) return 0;
    return 1;
}

static int validDate(const char* s)
{
    int y, m, d;
    char extra;
    int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    if (strlen(s) != 10 || sscanf(s, "%4d-%2d-%2d%c", &y, &m, &d, &extra) != 3) return 0;
    if ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0) days[1] = 29;
    return y >= 1900 && m >= 1 && m <= 12 && d >= 1 && d <= days[m - 1];
}

static int validTime(const char* s)
{
    int h, m;
    char extra;
    if (strlen(s) != 5 || sscanf(s, "%2d:%2d%c", &h, &m, &extra) != 2) return 0;
    return h >= 0 && h <= 23 && m >= 0 && m <= 59;
}

/* Makes user text safe to put inside an SQL statement (handles names like O'Brien) */
static void escape(char* dest, const char* src)
{
    mysql_real_escape_string(conn, dest, src, (unsigned long)strlen(src));
}

/* ---------------- Database helpers ---------------- */
static int runSQL(const char* sql)
{
    if (mysql_query(conn, sql) != 0) {
        print("Database error: %s\r\n", mysql_error(conn));
        return 0;
    }
    return 1;
}

static MYSQL_RES* selectSQL(const char* sql)
{
    MYSQL_RES* result;
    if (!runSQL(sql)) return NULL;
    result = mysql_store_result(conn);
    if (result == NULL) print("Database error: %s\r\n", mysql_error(conn));
    return result;
}

/* Returns the first value of a query as a number, or -1 on error / no row */
static int getNumber(const char* sql)
{
    MYSQL_RES* result = selectSQL(sql);
    MYSQL_ROW row;
    int value = -1;

    if (result == NULL) return -1;
    row = mysql_fetch_row(result);
    if (row != NULL && row[0] != NULL) value = atoi(row[0]);
    mysql_free_result(result);
    return value;
}

static int loadDoctors(void)
{
    MYSQL_RES* result = selectSQL("SELECT doctor_ID, name, speciality, patientQuotaPerDay FROM doctor");
    MYSQL_ROW row;
    Doctor* d = doctors;                 /* pointer to the next free struct */

    if (result == NULL) return 0;
    while (d < doctors + MAX_ITEMS && (row = mysql_fetch_row(result)) != NULL) {
        d->id = atoi(row[0]);
        snprintf(d->name, sizeof(d->name), "%s", row[1]);
        snprintf(d->speciality, sizeof(d->speciality), "%s", row[2]);
        d->quota = atoi(row[3]);
        d++;
    }
    mysql_free_result(result);
    return (int)(d - doctors);
}

static int loadPatients(void)
{
    MYSQL_RES* result = selectSQL("SELECT patient_ID, name, age, gender FROM patient");
    MYSQL_ROW row;
    Patient* p = patients;

    if (result == NULL) return 0;
    while (p < patients + MAX_ITEMS && (row = mysql_fetch_row(result)) != NULL) {
        p->id = atoi(row[0]);
        snprintf(p->name, sizeof(p->name), "%s", row[1]);
        p->age = atoi(row[2]);
        snprintf(p->gender, sizeof(p->gender), "%s", row[3]);
        p++;
    }
    mysql_free_result(result);
    return (int)(p - patients);
}

/* ---------------- Sorting and searching ---------------- */
static void swapPatients(Patient* a, Patient* b)
{
    Patient temp = *a;
    *a = *b;
    *b = temp;
}

static void bubbleSortPatients(Patient* list, int n)
{
    int i, j, swapped;
    for (i = 0; i < n - 1; i++) {
        swapped = 0;
        for (j = 0; j < n - 1 - i; j++) {
            if (list[j].id > list[j + 1].id) {
                swapPatients(&list[j], &list[j + 1]);
                swapped = 1;
            }
        }
        if (!swapped) break;
    }
}

/* Binary search: the list must already be sorted by ID */
static Patient* findPatient(int id)
{
    int n = loadPatients();
    int low = 0, high = n - 1;

    bubbleSortPatients(patients, n);
    while (low <= high) {
        int mid = (low + high) / 2;
        if (patients[mid].id == id) return &patients[mid];
        if (patients[mid].id < id) low = mid + 1;
        else high = mid - 1;
    }
    return NULL;
}

/* Linear search */
static Doctor* findDoctor(int id)
{
    int n = loadDoctors();
    Doctor* d;
    for (d = doctors; d < doctors + n; d++)
        if (d->id == id) return d;
    return NULL;
}

static int countBooked(int doctorId, const char* date)
{
    char sql[SQL_LEN];
    snprintf(sql, sizeof(sql),
        "SELECT COUNT(*) FROM appointment WHERE doctor_ID=%d AND date='%s'", doctorId, date);
    return getNumber(sql);
}

/* ---------------- a. Register doctor ---------------- */
static void registerDoctor(char in[FIELDS][TEXT_LEN])
{
    char name[2 * TEXT_LEN], spec[2 * TEXT_LEN], pass[2 * TEXT_LEN], sql[SQL_LEN];

    if ((in[0][0] && (!isNumber(in[0]) || atoi(in[0]) == 0)) || !in[1][0] || !in[2][0] ||
        !isNumber(in[3]) || atoi(in[3]) == 0 || !in[4][0] || strlen(in[4]) > 50) {
        print("Enter a name, a speciality, a quota above 0 and a password (up to 50 characters). "
            "The ID must be a number or empty.\r\n");
        return;
    }
    escape(name, in[1]);
    escape(spec, in[2]);
    escape(pass, in[4]);
    snprintf(sql, sizeof(sql),
        "INSERT INTO doctor (doctor_ID, name, speciality, patientQuotaPerDay, password) "
        "VALUES (%s, '%s', '%s', %d, '%s')",
        in[0][0] ? in[0] : "NULL", name, spec, atoi(in[3]), pass);
    if (runSQL(sql))
        print("Doctor registered with ID %d.\r\n",
            in[0][0] ? atoi(in[0]) : (int)mysql_insert_id(conn));
}

/* ---------------- b. Register patient ---------------- */
static void registerPatient(char in[FIELDS][TEXT_LEN])
{
    char name[2 * TEXT_LEN], sql[SQL_LEN];
    const char* gender = NULL;

    if (_stricmp(in[3], "male") == 0) gender = "Male";
    if (_stricmp(in[3], "female") == 0) gender = "Female";

    if ((in[0][0] && (!isNumber(in[0]) || atoi(in[0]) == 0)) || !in[1][0] ||
        !isNumber(in[2]) || atoi(in[2]) > 130 || gender == NULL) {
        print("Enter a name, an age from 0 to 130 and Male or Female. The ID must be a number or empty.\r\n");
        return;
    }
    escape(name, in[1]);
    snprintf(sql, sizeof(sql),
        "INSERT INTO patient (patient_ID, name, age, gender) VALUES (%s, '%s', %d, '%s')",
        in[0][0] ? in[0] : "NULL", name, atoi(in[2]), gender);
    if (runSQL(sql))
        print("Patient registered with ID %d.\r\n",
            in[0][0] ? atoi(in[0]) : (int)mysql_insert_id(conn));
}

/* ---------------- c. Book appointment ---------------- */
static void showAvailable(const char* speciality, const char* date)
{
    int table[MAX_ITEMS][2];   /* 2D array: [row][0] = doctor index, [row][1] = free slots */
    int n = loadDoctors();
    int rows = 0, i, j;

    for (i = 0; i < n; i++) {
        if (_stricmp(doctors[i].speciality, speciality) == 0) {
            int booked = countBooked(doctors[i].id, date);
            if (booked >= 0 && booked < doctors[i].quota) {
                table[rows][0] = i;
                table[rows][1] = doctors[i].quota - booked;
                rows++;
            }
        }
    }

    /* Bubble sort: the doctor with the most free slots comes first */
    for (i = 0; i < rows - 1; i++)
        for (j = 0; j < rows - 1 - i; j++)
            if (table[j][1] < table[j + 1][1]) {
                int index = table[j][0], free_ = table[j][1];
                table[j][0] = table[j + 1][0];
                table[j][1] = table[j + 1][1];
                table[j + 1][0] = index;
                table[j + 1][1] = free_;
            }

    if (rows == 0) {
        print("No %s doctor is available on %s.\r\n", speciality, date);
        return;
    }
    print("Available %s doctors on %s:\r\n", speciality, date);
    for (i = 0; i < rows; i++) {
        Doctor* d = &doctors[table[i][0]];
        print("  ID %d  %s  (%d free)\r\n", d->id, d->name, table[i][1]);
    }
    print("\r\nType a Doctor ID, a time and a Patient ID, then press Submit.\r\n");
}

static void bookAppointment(char in[FIELDS][TEXT_LEN])
{
    char sql[SQL_LEN];
    Doctor* d;
    Patient* p;

    if (!in[0][0] || !validDate(in[1])) {
        print("Enter a speciality and a date as YYYY-MM-DD.\r\n");
        return;
    }
    if (!in[4][0]) {
        showAvailable(in[0], in[1]);
        return;
    }
    if (!validTime(in[2]) || !isNumber(in[3]) || !isNumber(in[4])) {
        print("Enter the time as HH:MM, and number IDs for the patient and doctor.\r\n");
        return;
    }
    p = findPatient(atoi(in[3]));
    if (p == NULL) { print("Patient not found.\r\n"); return; }
    d = findDoctor(atoi(in[4]));
    if (d == NULL) { print("Doctor not found.\r\n"); return; }
    if (_stricmp(d->speciality, in[0]) != 0) {
        print("Dr. %s is not a %s doctor.\r\n", d->name, in[0]);
        return;
    }
    if (countBooked(d->id, in[1]) >= d->quota) {
        print("Rejected: Dr. %s's quota for %s is full.\r\n", d->name, in[1]);
        return;
    }
    snprintf(sql, sizeof(sql),
        "SELECT COUNT(*) FROM appointment WHERE date='%s' AND time='%s:00' "
        "AND (doctor_ID=%d OR patient_ID=%d)", in[1], in[2], d->id, p->id);
    if (getNumber(sql) != 0) {
        print("Rejected: the doctor or the patient already has an appointment at that time.\r\n");
        return;
    }
    snprintf(sql, sizeof(sql),
        "INSERT INTO appointment (date, time, doctor_ID, patient_ID, prescreption_ID) "
        "VALUES ('%s', '%s:00', %d, %d, NULL)", in[1], in[2], d->id, p->id);
    if (runSQL(sql))
        print("Booked. Appointment ID %d: %s with Dr. %s.\r\n",
            (int)mysql_insert_id(conn), p->name, d->name);
}

/* ---------------- d. Cancel appointment ---------------- */
static void cancelAppointment(char in[FIELDS][TEXT_LEN])
{
    char sql[SQL_LEN];

    if (!isNumber(in[0])) { print("Enter the appointment ID.\r\n"); return; }

    /* Only appointments without a report can be cancelled */
    snprintf(sql, sizeof(sql),
        "DELETE FROM appointment WHERE appointment_ID=%d AND prescreption_ID IS NULL",
        atoi(in[0]));
    if (!runSQL(sql)) return;
    if (mysql_affected_rows(conn) == 1)
        print("Appointment cancelled. The doctor's slot is free again.\r\n");
    else
        print("Not cancelled: no such appointment, or it is already completed.\r\n");
}

/* ---------------- e. Doctor's report ---------------- */
static void registerReport(char in[FIELDS][TEXT_LEN])
{
    char diag[2 * TEXT_LEN], plan[2 * TEXT_LEN], injury[2 * TEXT_LEN], complaint[2 * TEXT_LEN];
    char sql[SQL_LEN], date[11] = "", time_[6] = "", extra;
    MYSQL_RES* result;
    MYSQL_ROW row;
    int appointmentId, doctorId = 0, patientId = 0, prescriptionId, ok;

    if (!isNumber(in[0]) || !in[1][0] || !in[2][0] || !in[3][0] || !in[4][0] ||
        sscanf(in[5], "%10s %5s %c", date, time_, &extra) != 2 ||
        !validDate(date) || !validTime(time_)) {
        print("Fill in every box. The last one looks like 2026-12-20 18:00.\r\n");
        return;
    }
    appointmentId = atoi(in[0]);
    snprintf(sql, sizeof(sql),
        "SELECT doctor_ID, patient_ID FROM appointment "
        "WHERE appointment_ID=%d AND prescreption_ID IS NULL", appointmentId);
    result = selectSQL(sql);
    if (result == NULL) return;
    row = mysql_fetch_row(result);
    if (row != NULL) {
        doctorId = atoi(row[0]);
        patientId = atoi(row[1]);
    }
    mysql_free_result(result);
    if (doctorId == 0) {
        print("No pending appointment with that ID.\r\n");
        return;
    }

    escape(diag, in[1]);
    escape(plan, in[2]);
    escape(injury, in[3]);
    escape(complaint, in[4]);

    /* The three changes are saved together or not at all */
    if (!runSQL("START TRANSACTION")) return;

    snprintf(sql, sizeof(sql),
        "INSERT INTO prescreption (Diagnoses, recoveryPlan, doctor_ID) VALUES ('%s', '%s', %d)",
        diag, plan, doctorId);
    ok = runSQL(sql);
    if (ok) {
        prescriptionId = (int)mysql_insert_id(conn);
        snprintf(sql, sizeof(sql),
            "UPDATE appointment SET prescreption_ID=%d WHERE appointment_ID=%d",
            prescriptionId, appointmentId);
        ok = runSQL(sql);
    }
    if (ok) {
        snprintf(sql, sizeof(sql),
            "INSERT INTO medical_record (time_of_Injury, injury, complaint, appointment_ID, patient_ID) "
            "VALUES ('%s %s:00', '%s', '%s', %d, %d)",
            date, time_, injury, complaint, appointmentId, patientId);
        ok = runSQL(sql);
    }

    if (ok && runSQL("COMMIT")) print("Report saved to the patient's record.\r\n");
    else runSQL("ROLLBACK");
}

/* ---------------- f and g. View records ---------------- */
static void printRows(const char* sql, const char* otherPerson)
{
    MYSQL_RES* result = selectSQL(sql);
    MYSQL_ROW row;
    int count = 0;

    if (result == NULL) return;
    while ((row = mysql_fetch_row(result)) != NULL) {
        print("%d) Appointment %s on %s at %s, %s %s\r\n",
            ++count, row[0], row[1], row[2], otherPerson, row[3]);
        if (row[4] != NULL)
            print("     Diagnosis: %s\r\n     Recovery plan: %s\r\n", row[4], row[5]);
        else
            print("     Waiting for the doctor's report\r\n");
        if (row[6] != NULL)
            print("     Condition: %s\r\n     Complaint: %s\r\n     Started: %s\r\n",
                row[6], row[7], row[8]);
    }
    if (count == 0) print("No appointments yet.\r\n");
    mysql_free_result(result);
}

static void viewRecord(const char* idText, int isPatient)
{
    char sql[SQL_LEN];
    int id;

    if (!isNumber(idText)) { print("Enter a number ID.\r\n"); return; }
    id = atoi(idText);

    if (isPatient) {
        Patient* p = findPatient(id);
        if (p == NULL) { print("Patient not found.\r\n"); return; }
        print("Patient %d: %s, age %d, %s\r\n\r\n", p->id, p->name, p->age, p->gender);
    }
    else {
        Doctor* d = findDoctor(id);
        if (d == NULL) { print("Doctor not found.\r\n"); return; }
        print("Doctor %d: %s, %s, quota %d per day\r\n\r\n",
            d->id, d->name, d->speciality, d->quota);
    }

    snprintf(sql, sizeof(sql),
        "SELECT a.appointment_ID, a.date, a.time, x.name, r.Diagnoses, r.recoveryPlan, "
        "m.injury, m.complaint, m.time_of_Injury FROM appointment a "
        "JOIN %s x ON x.%s = a.%s "
        "LEFT JOIN prescreption r ON r.prescreption_ID = a.prescreption_ID "
        "LEFT JOIN medical_record m ON m.appointment_ID = a.appointment_ID "
        "WHERE a.%s = %d ORDER BY a.date, a.time",
        isPatient ? "doctor" : "patient",
        isPatient ? "doctor_ID" : "patient_ID",
        isPatient ? "doctor_ID" : "patient_ID",
        isPatient ? "patient_ID" : "doctor_ID", id);
    printRows(sql, isPatient ? "Dr." : "patient");
}

/* ---------------- h. List all patients ---------------- */
static void listpatients(void)
{
    int n = loadPatients();
    Patient* p;
    bubbleSortPatients(patients, n );
    printf("Patients: %d\r\n\r\n", n);
    for (p = patients; p < patients + n; p++)
        print("ID %d  %s, age %d, %s\r\n", p->id, p->name, p->age, p->gender);
}

/* ---------------- Passwords ---------------- */
static int isDirector(const char* password)
{
    return strcmp(password, DIRECTOR_PASSWORD) == 0;
}

static int isDoctorPassword(int doctorId, const char* password)
{
    char sql[SQL_LEN];
    MYSQL_RES* result;
    MYSQL_ROW row;
    int match;

    snprintf(sql, sizeof(sql), "SELECT password FROM doctor WHERE doctor_ID=%d", doctorId);
    result = selectSQL(sql);
    if (result == NULL) return 0;
    row = mysql_fetch_row(result);
    /* a doctor with no password set cannot log in */
    match = row != NULL && row[0][0] != '\0' && strcmp(row[0], password) == 0;
    mysql_free_result(result);
    return match;
}

/* A patient is assigned to a doctor if they have an appointment together */
static int isAssigned(int doctorId, int patientId)
{
    char sql[SQL_LEN];
    snprintf(sql, sizeof(sql),
        "SELECT COUNT(*) FROM appointment WHERE doctor_ID=%d AND patient_ID=%d",
        doctorId, patientId);
    return getNumber(sql) > 0;
}

static void viewPatientRecord(char in[FIELDS][TEXT_LEN])
{
    if (!isNumber(in[0]) || (in[1][0] && !isNumber(in[1]))) {
        print("Enter number IDs.\r\n");
        return;
    }
    if (!in[1][0]) {                       /* director */
        if (!isDirector(in[2])) { print("Access denied: wrong password.\r\n"); return; }
    }
    else {                               /* doctor */
        if (!isDoctorPassword(atoi(in[1]), in[2])) {
            print("Access denied: wrong Doctor ID or password.\r\n");
            return;
        }
        if (!isAssigned(atoi(in[1]), atoi(in[0]))) {
            print("Access denied: this patient is not assigned to you.\r\n");
            return;
        }
    }
    viewRecord(in[0], 1);
}

static void viewDoctorRecord(char in[FIELDS][TEXT_LEN])
{
    if (!isNumber(in[0])) { print("Enter a number ID.\r\n"); return; }
    if (!isDirector(in[1]) && !isDoctorPassword(atoi(in[0]), in[1])) {
        print("Access denied: wrong password.\r\n");
        return;
    }
    viewRecord(in[0], 0);
}

/* ---------------- GUI ---------------- */
static void showAction(int newAction)
{
    int i;
    action = newAction;
    SetWindowTextA(title, menuText[action]);
    for (i = 0; i < FIELDS; i++) {
        int used = fieldText[action][i] != NULL;
        SetWindowTextA(labels[i], used ? fieldText[action][i] : "");
        SetWindowTextA(boxes[i], "");
        /* show * instead of letters in password boxes */
        SendMessageA(boxes[i], EM_SETPASSWORDCHAR,
            used && strncmp(fieldText[action][i], "Password", 8) == 0 ? '*' : 0, 0);
        ShowWindow(labels[i], used ? SW_SHOW : SW_HIDE);
        ShowWindow(boxes[i], used ? SW_SHOW : SW_HIDE);
    }
    SetWindowTextA(outBox, "");
}

static void submit(void)
{
    char in[FIELDS][TEXT_LEN];     /* 2D array of characters: one string per box */
    int i;

    for (i = 0; i < FIELDS; i++)
        GetWindowTextA(boxes[i], in[i], TEXT_LEN);
    output[0] = '\0';

    switch (action) {
    case 0: registerDoctor(in); break;
    case 1: registerPatient(in); break;
    case 2: bookAppointment(in); break;
    case 3: cancelAppointment(in); break;
    case 4: registerReport(in); break;
    case 5: viewPatientRecord(in); break;
    case 6: viewDoctorRecord(in); break;
    case 7: listpatients(); break;
    }
    SetWindowTextA(outBox, output);
}

static HWND makeControl(HWND parent, const char* type, const char* text, DWORD style,
    int x, int y, int w, int h, int id)
{
    HWND control = CreateWindowExA(0, type, text, WS_CHILD | WS_VISIBLE | style,
        x, y, w, h, parent, (HMENU)(INT_PTR)id,
        GetModuleHandleA(NULL), NULL);
    SendMessageA(control, WM_SETFONT, (WPARAM)GetStockObject(DEFAULT_GUI_FONT), TRUE);
    return control;
}

static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    int i, id;

    switch (message) {
    case WM_CREATE:
        for (i = 0; i < ACTIONS; i++)
            makeControl(window, "BUTTON", menuText[i], BS_PUSHBUTTON,
                10, 10 + i * 36, 200, 32, ID_MENU + i);
        title = makeControl(window, "STATIC", "", 0, 230, 14, 400, 20, 0);
        for (i = 0; i < FIELDS; i++) {
            labels[i] = makeControl(window, "STATIC", "", 0, 230, 44 + i * 32, 190, 20, 0);
            boxes[i] = makeControl(window, "EDIT", "", WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                430, 40 + i * 32, 320, 24, 0);
            SendMessageA(boxes[i], EM_SETLIMITTEXT, 100, 0);
        }
        makeControl(window, "BUTTON", "Submit", BS_DEFPUSHBUTTON, 430, 240, 120, 30, ID_SUBMIT);
        outBox = makeControl(window, "EDIT", "",
            WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            10, 300, 740, 250, 0);
        showAction(0);
        return 0;

    case WM_COMMAND:
        id = LOWORD(wParam);
        if (id >= ID_MENU && id < ID_MENU + ACTIONS) showAction(id - ID_MENU);
        if (action == 7) submit();
        else if (id == ID_SUBMIT) submit();
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(window, message, wParam, lParam);
}

int main(void)
{
    my_bool ssl_enforce = 0;
    my_bool ssl_verify = 0;
    WNDCLASSA wc = { 0 };
    HWND window;
    MSG msg;

    conn = mysql_init(NULL);
    if (conn == NULL) {
        printf("Initialization failed!\n");
        return 1;
    }
    mysql_options(conn, MYSQL_OPT_SSL_ENFORCE, &ssl_enforce);
    mysql_options(conn, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &ssl_verify);

    if (mysql_real_connect(conn, "127.0.0.1", "root", "", "hospital", 3306, NULL, 0) == NULL) {
        printf("Connection failed: %s\n", mysql_error(conn));
        mysql_close(conn);
        return 1;
    }

    wc.lpfnWndProc = windowProc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    wc.lpszClassName = "HospitalWindow";
    RegisterClassA(&wc);

    window = CreateWindowExA(0, "HospitalWindow", "Simple Hospital Management System",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 780, 600,
        NULL, NULL, wc.hInstance, NULL);
    ShowWindow(window, SW_SHOW);

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (!IsDialogMessageA(window, &msg)) {   /* lets Tab move between boxes */
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    mysql_close(conn);
    return 0;
}