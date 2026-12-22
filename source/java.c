// Java side of IBActivity, as far as the engine calls it during start-up.
#include <falso_jni/FalsoJNI.h>
#include <falso_jni/FalsoJNI_Impl.h>
#include <falso_jni/FalsoJNI_Logger.h>

#include "audio.h"
#include "utils/logger.h"

enum { M_XDPI = 1, M_REFRESH, M_TOAST, M_PLAY, M_STOP, M_VOLUME };

static jfloat getDisplayXDpi(jmethodID id, va_list args) { return 220.0f; } // PCH-1000/2000 panel
static jfloat getDisplayRefreshRate(jmethodID id, va_list args) { return 60.0f; }
static void showToast(jmethodID id, va_list args) { l_info("[java] showToast"); }

static void playSong(jmethodID id, va_list args) {
    jstring s = va_arg(args, jstring);
    const char *c = s ? jni->GetStringUTFChars(&jni, s, NULL) : NULL;
    l_info("[java] playSong(%s)", c ? c : "null");
    music_play(c);
    if (c) jni->ReleaseStringUTFChars(&jni, s, c);
}
static void stopSong(jmethodID id, va_list args) { l_info("[java] stopSong"); music_stop(); }
static void setSongVolume(jmethodID id, va_list args) { music_volume((float)va_arg(args, jdouble)); }

NameToMethodID nameToMethodId[] = {
    { M_XDPI, "getDisplayXDpi", METHOD_TYPE_FLOAT },
    { M_REFRESH, "getDisplayRefreshRate", METHOD_TYPE_FLOAT },
    { M_TOAST, "showToast", METHOD_TYPE_VOID },
    { M_PLAY, "playSong", METHOD_TYPE_VOID },
    { M_STOP, "stopSong", METHOD_TYPE_VOID },
    { M_VOLUME, "setSongVolume", METHOD_TYPE_VOID },
};

MethodsBoolean methodsBoolean[] = {};
MethodsByte methodsByte[] = {};
MethodsChar methodsChar[] = {};
MethodsDouble methodsDouble[] = {};
MethodsFloat methodsFloat[] = {
    { M_XDPI, getDisplayXDpi },
    { M_REFRESH, getDisplayRefreshRate },
};
MethodsInt methodsInt[] = {};
MethodsLong methodsLong[] = {};
MethodsObject methodsObject[] = {};
MethodsShort methodsShort[] = {};
MethodsVoid methodsVoid[] = { { M_TOAST, showToast }, { M_PLAY, playSong }, { M_STOP, stopSong }, { M_VOLUME, setSongVolume } };

NameToFieldID nameToFieldId[] = {};
FieldsBoolean fieldsBoolean[] = {};
FieldsByte fieldsByte[] = {};
FieldsChar fieldsChar[] = {};
FieldsDouble fieldsDouble[] = {};
FieldsFloat fieldsFloat[] = {};
FieldsInt fieldsInt[] = {};
FieldsObject fieldsObject[] = {};
FieldsLong fieldsLong[] = {};
FieldsShort fieldsShort[] = {};

__FALSOJNI_IMPL_CONTAINER_SIZES
