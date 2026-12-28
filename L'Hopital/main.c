/*#include <stdio.h>
#include <mysql.h>

void viewPatients(MYSQL* conn)
{
    MYSQL_RES* result;
    MYSQL_ROW row;

    if (mysql_query(conn, "SELECT * FROM patient") != 0)
    {
        printf("Error: %s\n", mysql_error(conn));
        return;
    }

    result = mysql_store_result(conn);

    if (result == NULL)
    {
        printf("Error retrieving data: %s\n", mysql_error(conn));
        return;
    }

    printf("\n========== PATIENT LIST ==========\n");

    while ((row = mysql_fetch_row(result)) != NULL)
    {
        printf("ID: %s | Name: %s | Age: %s | Gender: %s\n",
            row[0], row[1], row[2], row[3]);
    }

    mysql_free_result(result);
}

int main()
{
    MYSQL* conn;

    conn = mysql_init(NULL);

    if (conn == NULL)
    {
        printf("Initialization failed!\n");
        return 1;
    }

    my_bool ssl_enforce = 0;
    my_bool ssl_verify = 0;

    mysql_options(conn, MYSQL_OPT_SSL_ENFORCE, &ssl_enforce);
    mysql_options(conn, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &ssl_verify);

    if (mysql_real_connect(conn, "127.0.0.1", "root", "",
        "hospital", 3306, NULL, 0) == NULL)
    {
        printf("Connection failed: %s\n", mysql_error(conn));
        mysql_close(conn);
        return 1;
    }

    printf("Connected successfully!\n");

    viewPatients(conn);

    mysql_close(conn);

    return 0;
}*/