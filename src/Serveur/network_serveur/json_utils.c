#include "server.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

int extract_int_from_json(const char *json, const char *key, int *value)
{
    char search[100];
    snprintf(search, sizeof(search), "\"%s\":", key);

    printf("[JSON] Recherche de '%s' dans: %.200s\n", search, json);

    char *pos = strstr(json, search);
    if (!pos)
    {
        printf("[JSON] Clé '%s' NON TROUVÉE\n", key);
        return 0;
    }

    pos += strlen(search);

    // Sauter les espaces
    while (*pos == ' ' || *pos == '\t' || *pos == '\n' || *pos == '\r')
        pos++;

    printf("[JSON] Position après clé '%s': %s\n", key, pos);

    *value = atoi(pos);
    printf("[JSON] Clé '%s' = %d\n", key, *value);
    return 1;
}

int extract_string_from_json(const char *json, const char *key, char *buffer, size_t buffer_size)
{
    char search[100];
    snprintf(search, sizeof(search), "\"%s\":\"", key);

    char *start = strstr(json, search);
    if (!start)
        return 0;

    start += strlen(search);
    char *end = strchr(start, '"');
    if (!end)
        return 0;

    size_t len = end - start;
    if (len >= buffer_size)
        len = buffer_size - 1;

    strncpy(buffer, start, len);
    buffer[len] = '\0';
    return 1;
}
