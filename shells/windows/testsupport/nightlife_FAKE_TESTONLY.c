/* TEST ONLY fake bridge. Never package or use in release builds. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define OK 0
#define INVALID_HANDLE 1
#define UTF8 3
#define TXN 6
typedef struct { char text[4096]; int dirty, active; } Doc;
typedef struct { uint64_t id; unsigned char *p; size_t n; } Buf;
static Doc docs[128]; static int doc_used[128]; static unsigned char buffers[128][8192]; static size_t blen[128]; static int bused[128]; static int txn_doc=-1; static uint32_t trap;
uint32_t blood_last_trap_code(void){return trap;}
int32_t blood_thread_enter(void){return 0;} void blood_thread_leave(void){}
uint32_t nl_abi_version(void){return 0x10000;}
int32_t nl_ctx_new(uint32_t a,uint32_t b,uint64_t*out){(void)a;(void)b;*out=1;return OK;}
int32_t nl_ctx_free(uint64_t c){(void)c;return OK;}
int32_t nl_ctx_last_error(uint64_t c,uint64_t*out){(void)c;*out=0;return OK;}
static uint64_t mkbuf(const void*p,size_t n){int i;for(i=0;i<128&&bused[i];i++);if(i==128)return 0;bused[i]=1;blen[i]=n;memcpy(buffers[i],p,n);return i+1;}
int32_t nl_buf_len(uint64_t c,uint64_t b,uint64_t*out){(void)c;if(!b||b>128||!bused[b-1])return INVALID_HANDLE;*out=blen[b-1];return OK;}
int32_t nl_buf_copy(uint64_t c,uint64_t b,uint8_t*d,size_t n){(void)c;if(!b||b>128||!bused[b-1])return INVALID_HANDLE;if(n<blen[b-1])return 7;memcpy(d,buffers[b-1],blen[b-1]);return OK;}
int32_t nl_buf_free(uint64_t c,uint64_t b){(void)c;if(!b||b>128||!bused[b-1])return INVALID_HANDLE;bused[b-1]=0;return OK;}
int32_t nl_doc_new(uint64_t c,uint64_t*out){(void)c;int i;for(i=0;i<128&&doc_used[i];i++);if(i==128)return 11;doc_used[i]=1;docs[i]=(Doc){.active=0};*out=i+1;return OK;}
int32_t nl_doc_open_docx(uint64_t c,const uint8_t*p,size_t n,uint64_t*out){(void)c;for(size_t i=0;i<n;i++)if(p[i]>=0x80)return UTF8;int r=nl_doc_new(c,out);if(r)return r;Doc*d=&docs[*out-1];size_t len=n<4000?n:4000;memcpy(d->text,p,len);d->text[len]=0;return OK;}
int32_t nl_doc_close(uint64_t c,uint64_t d){(void)c;if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;doc_used[d-1]=0;return OK;}
int32_t nl_doc_save_docx(uint64_t c,uint64_t d,uint64_t*out){if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;*out=mkbuf(docs[d-1].text,strlen(docs[d-1].text));(void)c;return *out?OK:11;}
int32_t nl_doc_paragraph_count(uint64_t c,uint64_t d,uint64_t*out){(void)c;if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;*out=1;return OK;}
int32_t nl_doc_paragraph_text(uint64_t c,uint64_t d,uint64_t p,uint64_t*out){if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;if(p)return 7;*out=mkbuf(docs[d-1].text,strlen(docs[d-1].text));(void)c;return OK;}
int32_t nl_doc_fidelity_report(uint64_t c,uint64_t d,uint64_t*out){(void)c;if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;const char*s="{\"format\":\"docx\",\"level\":\"F1\",\"unsupported\":[],\"content_loss\":false}";*out=mkbuf(s,strlen(s));return OK;}
int32_t nl_doc_is_dirty(uint64_t c,uint64_t d,uint32_t*out){(void)c;if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;*out=docs[d-1].dirty;return OK;}
int32_t nl_txn_begin(uint64_t c,uint64_t d,uint64_t*out){(void)c;if(txn_doc>=0)return TXN;if(!d||d>128||!doc_used[d-1])return INVALID_HANDLE;txn_doc=d-1;*out=d;return OK;}
int32_t nl_txn_insert_text(uint64_t c,uint64_t t,uint64_t p,uint64_t o,const uint8_t*s,size_t n){(void)c;(void)p;if(txn_doc<0||t!=txn_doc+1)return TXN;Doc*d=&docs[txn_doc];size_t z=strlen(d->text);if(o>z||z+n>=sizeof(d->text))return 7;memmove(d->text+o+n,d->text+o,z-o+1);memcpy(d->text+o,s,n);return OK;}
int32_t nl_txn_delete_text(uint64_t c,uint64_t t,uint64_t p,uint64_t o,uint64_t n){(void)c;(void)t;(void)p;(void)o;(void)n;return TXN;}
int32_t nl_txn_set_format(uint64_t c,uint64_t t,uint64_t p,uint64_t o,uint64_t n,uint32_t m,uint32_t v){(void)c;(void)t;(void)p;(void)o;(void)n;(void)m;(void)v;return TXN;}
int32_t nl_txn_commit(uint64_t c,uint64_t t){(void)c;if(txn_doc<0||t!=txn_doc+1)return TXN;docs[txn_doc].dirty=1;txn_doc=-1;return OK;}
int32_t nl_txn_abort(uint64_t c,uint64_t t){(void)c;if(txn_doc<0||t!=txn_doc+1)return TXN;txn_doc=-1;return OK;}
int32_t nl_doc_undo(uint64_t c,uint64_t d,uint32_t*out){(void)c;(void)d;*out=0;return OK;} int32_t nl_doc_redo(uint64_t c,uint64_t d,uint32_t*out){return nl_doc_undo(c,d,out);}
int32_t nl_doc_layout(uint64_t c,uint64_t d,uint32_t w,uint64_t*out){(void)c;(void)d;(void)w;const char*s="{\"v\":1,\"lines\":[]}";*out=mkbuf(s,strlen(s));return OK;}
int32_t nl_command_list(uint64_t c,uint64_t*out){(void)c;const char*s="{\"v\":1,\"commands\":[{\"id\":\"file.save_as\",\"label\":\"Save As\",\"shortcut\":{\"default\":\"F12\",\"apple\":\"Shift+Command+S\"},\"owner\":\"document\"}]}";*out=mkbuf(s,strlen(s));return OK;}
