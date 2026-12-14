#include "accessor_app.h"

// Fct d'entrée de l'appli
extern "C" int32_t accessor_app(void* p) {
    UNUSED(p);
    AccessorApp* app = new AccessorApp();
    app->run();
    delete app;

    return 255;
}
