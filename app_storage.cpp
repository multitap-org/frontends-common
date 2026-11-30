// Where the frontend's folder lives on desktop and Android: the real filesystem (see app_storage.h; the browser's is app_storage_web.cpp).

#include "app_storage.h"

void app_storage_init(const char* folder_name)
{
    (void)folder_name;
}

void app_storage_flush()
{
}
