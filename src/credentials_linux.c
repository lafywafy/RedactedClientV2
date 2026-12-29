#include "credentials.h"
#include <libsecret/secret.h>

static const SecretSchema schema={
    "com.redactedclient.launcher",SECRET_SCHEMA_NONE,
    {{"uuid",SECRET_SCHEMA_ATTRIBUTE_STRING},{NULL,0}}
};
bool secret_save(const char *id,const char *value) {
    return secret_password_store_sync(&schema,SECRET_COLLECTION_DEFAULT,"Redacted Client V2",
        value,NULL,NULL,"uuid",id,NULL);
}
char *secret_load(const char *id) {
    char *secret=secret_password_lookup_sync(&schema,NULL,NULL,"uuid",id,NULL);
    if(!secret) return NULL;
    char *result=SDL_strdup(secret);
    secret_password_free(secret);
    return result;
}
bool secret_remove(const char *id) {
    GError *error=NULL;
    gboolean removed=secret_password_clear_sync(&schema,NULL,&error,"uuid",id,NULL);
    g_clear_error(&error);
    return removed;
}
