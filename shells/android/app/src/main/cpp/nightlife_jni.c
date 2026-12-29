/*
 * JNI glue for nightlife.h: one function per C function, marshalling only.
 * No document rules, no retries, no defaults. Status codes go back to Kotlin unchanged.
 */
#include <jni.h>
#include <stdint.h>
#include <string.h>

#include "nightlife.h"

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_ctxNew(JNIEnv *env, jobject self, jint major, jint minor, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_ctx_new((uint32_t)major, (uint32_t)minor, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_ctxFree(JNIEnv *env, jobject self, jlong ctx)
{
    int32_t status = nl_ctx_free((uint64_t)ctx);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_ctxLastError(JNIEnv *env, jobject self, jlong ctx, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_ctx_last_error((uint64_t)ctx, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_bufLen(JNIEnv *env, jobject self, jlong ctx, jlong buf, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_buf_len((uint64_t)ctx, (uint64_t)buf, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_bufCopy(JNIEnv *env, jobject self, jlong ctx, jlong buf, jbyteArray dst)
{
    jbyte *dst_p = (*env)->GetByteArrayElements(env, dst, NULL);
    if (dst_p == NULL) return NL_E_INTERNAL;
    size_t dst_n = (size_t)(*env)->GetArrayLength(env, dst);
    int32_t status = nl_buf_copy((uint64_t)ctx, (uint64_t)buf, (uint8_t *)dst_p, dst_n);
    (*env)->ReleaseByteArrayElements(env, dst, dst_p, 0);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_bufFree(JNIEnv *env, jobject self, jlong ctx, jlong buf)
{
    int32_t status = nl_buf_free((uint64_t)ctx, (uint64_t)buf);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docNew(JNIEnv *env, jobject self, jlong ctx, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_new((uint64_t)ctx, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docOpenDocx(JNIEnv *env, jobject self, jlong ctx, jbyteArray data, jlongArray out)
{
    jbyte *data_p = (*env)->GetByteArrayElements(env, data, NULL);
    if (data_p == NULL) return NL_E_INTERNAL;
    size_t data_n = (size_t)(*env)->GetArrayLength(env, data);
    uint64_t out_v = 0;
    int32_t status = nl_doc_open_docx((uint64_t)ctx, (const uint8_t *)data_p, data_n, &out_v);
    (*env)->ReleaseByteArrayElements(env, data, data_p, JNI_ABORT);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docSaveDocx(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_save_docx((uint64_t)ctx, (uint64_t)doc, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docClose(JNIEnv *env, jobject self, jlong ctx, jlong doc)
{
    int32_t status = nl_doc_close((uint64_t)ctx, (uint64_t)doc);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docParagraphCount(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_paragraph_count((uint64_t)ctx, (uint64_t)doc, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docParagraphText(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlong para, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_paragraph_text((uint64_t)ctx, (uint64_t)doc, (uint64_t)para, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docFidelityReport(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_fidelity_report((uint64_t)ctx, (uint64_t)doc, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docIsDirty(JNIEnv *env, jobject self, jlong ctx, jlong doc, jintArray out)
{
    uint32_t out_v = 0;
    int32_t status = nl_doc_is_dirty((uint64_t)ctx, (uint64_t)doc, &out_v);
    jint out_j = (jint)out_v;
    (*env)->SetIntArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnBegin(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_txn_begin((uint64_t)ctx, (uint64_t)doc, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnInsertText(JNIEnv *env, jobject self, jlong ctx, jlong txn, jlong para, jlong offset, jbyteArray text)
{
    jbyte *text_p = (*env)->GetByteArrayElements(env, text, NULL);
    if (text_p == NULL) return NL_E_INTERNAL;
    size_t text_n = (size_t)(*env)->GetArrayLength(env, text);
    int32_t status = nl_txn_insert_text((uint64_t)ctx, (uint64_t)txn, (uint64_t)para, (uint64_t)offset, (const uint8_t *)text_p, text_n);
    (*env)->ReleaseByteArrayElements(env, text, text_p, JNI_ABORT);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnDeleteText(JNIEnv *env, jobject self, jlong ctx, jlong txn, jlong para, jlong offset, jlong length)
{
    int32_t status = nl_txn_delete_text((uint64_t)ctx, (uint64_t)txn, (uint64_t)para, (uint64_t)offset, (uint64_t)length);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnSetFormat(JNIEnv *env, jobject self, jlong ctx, jlong txn, jlong para, jlong offset, jlong length, jint mask, jint values)
{
    int32_t status = nl_txn_set_format((uint64_t)ctx, (uint64_t)txn, (uint64_t)para, (uint64_t)offset, (uint64_t)length, (uint32_t)mask, (uint32_t)values);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnCommit(JNIEnv *env, jobject self, jlong ctx, jlong txn)
{
    int32_t status = nl_txn_commit((uint64_t)ctx, (uint64_t)txn);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_txnAbort(JNIEnv *env, jobject self, jlong ctx, jlong txn)
{
    int32_t status = nl_txn_abort((uint64_t)ctx, (uint64_t)txn);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docUndo(JNIEnv *env, jobject self, jlong ctx, jlong doc, jintArray out)
{
    uint32_t out_v = 0;
    int32_t status = nl_doc_undo((uint64_t)ctx, (uint64_t)doc, &out_v);
    jint out_j = (jint)out_v;
    (*env)->SetIntArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docRedo(JNIEnv *env, jobject self, jlong ctx, jlong doc, jintArray out)
{
    uint32_t out_v = 0;
    int32_t status = nl_doc_redo((uint64_t)ctx, (uint64_t)doc, &out_v);
    jint out_j = (jint)out_v;
    (*env)->SetIntArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docLayout(JNIEnv *env, jobject self, jlong ctx, jlong doc, jint width, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_layout((uint64_t)ctx, (uint64_t)doc, (uint32_t)width, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_commandList(JNIEnv *env, jobject self, jlong ctx, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_command_list((uint64_t)ctx, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_abiVersion(JNIEnv *env, jobject self)
{
    return (jint)nl_abi_version();
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_threadEnter(JNIEnv *env, jobject self)
{
    return blood_thread_enter();
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_lastTrapCode(JNIEnv *env, jobject self)
{
    return blood_last_trap_code();
}

/* Returned as bytes, not jstring: NewStringUTF aborts on input that is not modified UTF-8. */
JNIEXPORT jbyteArray JNICALL
Java_org_nightlife_nightword_bridge_JniNative_lastTrapMessage(JNIEnv *env, jobject self)
{
    const char *msg = blood_last_trap_msg();
    jsize n = 0;
    while (msg != NULL && msg[n] != '\0') n++;
    jbyteArray out = (*env)->NewByteArray(env, n);
    if (out != NULL && n > 0) (*env)->SetByteArrayRegion(env, out, 0, n, (const jbyte *)msg);
    return out;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docMarkSaved(JNIEnv *env, jobject self, jlong ctx, jlong doc)
{
    return nl_doc_mark_saved((uint64_t)ctx, (uint64_t)doc);
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docBoundary(JNIEnv *env, jobject self, jlong ctx, jlong doc, jlong para,
                                                          jlong offset, jint kind, jint dir, jlongArray out)
{
    uint64_t out_v = 0;
    int32_t status = nl_doc_boundary((uint64_t)ctx, (uint64_t)doc, (uint64_t)para, (uint64_t)offset,
                                     (uint32_t)kind, (uint32_t)dir, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
}

JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_headerAbiMinor(JNIEnv *env, jobject self)
{
    return NL_ABI_MINOR;
}

/* Contract 1.2. Against an older header this is a refusal, and NightlifeCore never calls it. */
JNIEXPORT jint JNICALL
Java_org_nightlife_nightword_bridge_JniNative_docLayoutRange(JNIEnv *env, jobject self, jlong ctx, jlong doc, jint width,
                                                             jlong y_from, jlong y_to, jlongArray out)
{
#if NL_ABI_MINOR >= 2
    uint64_t out_v = 0;
    int32_t status = nl_doc_layout_range((uint64_t)ctx, (uint64_t)doc, (uint32_t)width, (uint64_t)y_from,
                                         (uint64_t)y_to, &out_v);
    jlong out_j = (jlong)out_v;
    (*env)->SetLongArrayRegion(env, out, 0, 1, &out_j);
    return status;
#else
    return NL_E_UNSUPPORTED;
#endif
}

/* The header's own English sentence for a status; used where nl_ctx_last_error has nothing for the user. */
JNIEXPORT jbyteArray JNICALL
Java_org_nightlife_nightword_bridge_JniNative_statusText(JNIEnv *env, jobject self, jint status)
{
#if NL_ABI_MINOR >= 2
    const char *text = nl_status_text((int32_t)status);
#else
    const char *text = "";
#endif
    jsize n = (jsize)strlen(text);
    jbyteArray out = (*env)->NewByteArray(env, n);
    if (out != NULL) (*env)->SetByteArrayRegion(env, out, 0, n, (const jbyte *)text);
    return out;
}
