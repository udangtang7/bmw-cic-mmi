/* SH4 Linux test only: real AA core and real TLS server, memory transport.
 * Ephemeral test certificates and deterministic test entropy never leave lab. */
#include "aa_core.h"
#include "mbedtls/ssl.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/pk.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct phone {
    mbedtls_ssl_context ssl;
    unsigned char in[65536],out[65536];
    size_t il,ol;
    int version,tls,auth;
};
static unsigned rng=12345;
int cicaa_entropy(void *u,unsigned char *out,size_t n,size_t *olen)
{
    size_t i;(void)u;
    /* Deterministic fixture only. Production cicaa_entropy is NOT linked. */
    for(i=0;i<n;i++){rng=rng*1664525u+1013904223u;out[i]=(unsigned char)(rng>>24);}
    *olen=n;return 0;
}
static void logfn(const char *fmt,...){(void)fmt;}
static void status(const char *s){(void)s;}
static void frame(struct phone *p,unsigned id,const unsigned char *b,size_t n)
{
    unsigned char *d=p->out+p->ol;size_t len=n+2;
    assert(len<=65535&&p->ol+len+4<=sizeof(p->out));
    d[0]=0;d[1]=3;d[2]=(unsigned char)(len>>8);d[3]=(unsigned char)len;
    d[4]=(unsigned char)(id>>8);d[5]=(unsigned char)id;memcpy(d+6,b,n);p->ol+=len+4;
}
static int tls_send(void *u,const unsigned char *b,size_t n)
{frame(u,3,b,n);return (int)n;}
static int tls_recv(void *u,unsigned char *b,size_t n)
{
    struct phone *p=u;
    if(!p->il)return MBEDTLS_ERR_SSL_WANT_READ;
    if(n>p->il)n=p->il;
    memcpy(b,p->in,n);memmove(p->in,p->in+n,p->il-n);p->il-=n;return (int)n;
}
static int send_frame(void *u,const unsigned char *b,int n)
{
    struct phone *p=u;unsigned id;int r;
    static const unsigned char ver[]={0,1,0,1,0,0};
    assert(n>=6&&b[0]==0&&(((int)b[2]<<8)|b[3])==n-4);
    id=((unsigned)b[4]<<8)|b[5];
    if(id==1){assert(!p->version);p->version=1;frame(p,2,ver,sizeof ver);}
    else if(id==3){
        assert(p->version&&!p->auth&&p->il+(size_t)n-6<=sizeof p->in);
        memcpy(p->in+p->il,b+6,(size_t)n-6);p->il+=(size_t)n-6;
        r=mbedtls_ssl_handshake(&p->ssl);
        if(!r)p->tls=1;
        else if(r!=MBEDTLS_ERR_SSL_WANT_READ&&r!=MBEDTLS_ERR_SSL_WANT_WRITE){
            fprintf(stderr,"server TLS: -0x%x\n",-r);abort();
        }
    }else if(id==4){assert(p->tls);p->auth=1;}
    else abort();
    return n;
}
static int recv_frame(void *u,unsigned char *b,int n,int timeout)
{
    struct phone *p=u;size_t k;(void)timeout;
    if(!p->ol)return -1;
    k=p->ol<(size_t)n?p->ol:(size_t)n;
    memcpy(b,p->out,k);memmove(p->out,p->out+k,p->ol-k);p->ol-=k;return (int)k;
}
static unsigned char *load(const char *path,size_t *n)
{
    FILE *f=fopen(path,"rb");unsigned char *b;long z;
    assert(f&&fseek(f,0,SEEK_END)==0&&(z=ftell(f))>0&&fseek(f,0,SEEK_SET)==0);
    b=malloc((size_t)z+1);assert(b&&fread(b,1,(size_t)z,f)==(size_t)z);
    fclose(f);b[z]=0;*n=(size_t)z+1;return b;
}
int main(int argc,char **argv)
{
    static struct phone p;
    mbedtls_entropy_context entropy;mbedtls_ctr_drbg_context drbg;
    mbedtls_x509_crt crt;mbedtls_pk_context key;mbedtls_ssl_config cfg;
    unsigned char *cert,*priv;size_t cn,kn;aa_transport_t t;aa_pki_t pki;char summary[256];
    assert(argc==3);
    cert=load(argv[1],&cn);priv=load(argv[2],&kn);
    mbedtls_entropy_init(&entropy);mbedtls_ctr_drbg_init(&drbg);
    mbedtls_x509_crt_init(&crt);mbedtls_pk_init(&key);mbedtls_ssl_init(&p.ssl);mbedtls_ssl_config_init(&cfg);
    assert(!mbedtls_entropy_add_source(&entropy,cicaa_entropy,0,32,MBEDTLS_ENTROPY_SOURCE_STRONG));
    assert(!mbedtls_ctr_drbg_seed(&drbg,mbedtls_entropy_func,&entropy,(const unsigned char *)"phone-test",10));
    assert(!mbedtls_x509_crt_parse(&crt,cert,cn));
    assert(!mbedtls_pk_parse_key(&key,priv,kn,0,0,mbedtls_ctr_drbg_random,&drbg));
    assert(!mbedtls_ssl_config_defaults(&cfg,MBEDTLS_SSL_IS_SERVER,MBEDTLS_SSL_TRANSPORT_STREAM,MBEDTLS_SSL_PRESET_DEFAULT));
    mbedtls_ssl_conf_authmode(&cfg,MBEDTLS_SSL_VERIFY_NONE);
    mbedtls_ssl_conf_rng(&cfg,mbedtls_ctr_drbg_random,&drbg);
    assert(!mbedtls_ssl_conf_own_cert(&cfg,&crt,&key));
    assert(!mbedtls_ssl_setup(&p.ssl,&cfg));
    mbedtls_ssl_set_bio(&p.ssl,&p,tls_send,tls_recv,0);
    t.ctx=&p;t.send=send_frame;t.recv=recv_frame;
    pki.crt=cert;pki.crt_len=cn;pki.key=priv;pki.key_len=kn;pki.origin="ephemeral-test";
    assert(aa_session(&t,&pki,logfn,status,summary,sizeof summary)==3);
    assert(p.version&&p.tls&&p.auth);
    printf("real AA core: version, TLS 1.2 and AUTH_COMPLETE passed (%s)\n",summary);
    mbedtls_ssl_free(&p.ssl);mbedtls_ssl_config_free(&cfg);mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&crt);mbedtls_ctr_drbg_free(&drbg);mbedtls_entropy_free(&entropy);
    free(cert);free(priv);return 0;
}
