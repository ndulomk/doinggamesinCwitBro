#ifndef DB_H
#define DB_H

#include <sqlite3.h>

typedef struct {
    char name[64];
    int  races_won;
    int  cars_owned;
} PlayerSave;

int  db_init(const char *path);
void db_close(void);
int  db_save_player(const PlayerSave *p);
int  db_load_player(PlayerSave *p);

#endif