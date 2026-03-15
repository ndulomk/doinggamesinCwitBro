#include "db.h"
#include <stdio.h>
#include <string.h>

static sqlite3 *db = NULL;

int db_init(const char *path) {
    if (sqlite3_open(path, &db) != SQLITE_OK) {
        fprintf(stderr, "db_init: %s\n", sqlite3_errmsg(db));
        return 0;
    }

    const char *sql =
        "CREATE TABLE IF NOT EXISTS player ("
        "  id         INTEGER PRIMARY KEY,"
        "  name       TEXT NOT NULL DEFAULT 'Jovani',"
        "  races_won  INTEGER NOT NULL DEFAULT 0,"
        "  cars_owned INTEGER NOT NULL DEFAULT 1"
        ");";

    char *err = NULL;
    if (sqlite3_exec(db, sql, NULL, NULL, &err) != SQLITE_OK) {
        fprintf(stderr, "db_init schema: %s\n", err);
        sqlite3_free(err);
        return 0;
    }

    /* Seed row if empty */
    sqlite3_exec(db,
        "INSERT OR IGNORE INTO player (id, name) VALUES (1, 'Jovani');",
        NULL, NULL, NULL);

    return 1;
}

void db_close(void) {
    if (db) sqlite3_close(db);
    db = NULL;
}

int db_save_player(const PlayerSave *p) {
    sqlite3_stmt *stmt;
    const char *sql =
        "UPDATE player SET name=?, races_won=?, cars_owned=? WHERE id=1;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;

    sqlite3_bind_text(stmt, 1, p->name, -1, SQLITE_STATIC);
    sqlite3_bind_int (stmt, 2, p->races_won);
    sqlite3_bind_int (stmt, 3, p->cars_owned);

    int ok = sqlite3_step(stmt) == SQLITE_DONE;
    sqlite3_finalize(stmt);
    return ok;
}

int db_load_player(PlayerSave *p) {
    sqlite3_stmt *stmt;
    const char *sql =
        "SELECT name, races_won, cars_owned FROM player WHERE id=1;";

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return 0;

    int ok = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        strncpy(p->name, (const char *)sqlite3_column_text(stmt, 0), 63);
        p->races_won  = sqlite3_column_int(stmt, 1);
        p->cars_owned = sqlite3_column_int(stmt, 2);
        ok = 1;
    }

    sqlite3_finalize(stmt);
    return ok;
}