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
extern int cicaa_projection(void);
extern void cicaa_project(void);

struct phone {
    mbedtls_ssl_context ssl;
    unsigned char in[65536],out[65536];
    size_t il,ol;
    int version,tls,auth,step;
    unsigned tx_ch,tx_flags;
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
{
    struct phone *p=u;
    if(!p->auth)frame(p,3,b,n);
    else {
        unsigned char *d=p->out+p->ol;
        assert(n<=65535&&p->ol+4+n<=sizeof(p->out));
        d[0]=(unsigned char)p->tx_ch;d[1]=(unsigned char)(p->tx_flags|8);
        d[2]=(unsigned char)(n>>8);d[3]=(unsigned char)n;
        memcpy(d+4,b,n);p->ol+=4+n;
    }
    return (int)n;
}
static void request(struct phone *p,unsigned ch,unsigned flags,unsigned id,
                    const unsigned char *body,size_t n)
{
    unsigned char msg[256];
    assert(n<=sizeof(msg)-2);
    msg[0]=(unsigned char)(id>>8);msg[1]=(unsigned char)id;
    if(n)memcpy(msg+2,body,n);
    p->tx_ch=ch;p->tx_flags=flags;
    assert(mbedtls_ssl_write(&p->ssl,msg,n+2)==(int)n+2);
}
static void response(struct phone *p,unsigned ch,unsigned flags,unsigned id,
                     const unsigned char *body,size_t n)
{
    static const unsigned char zero[]={8,0},native[]={16,2};
    /* Every response advances the phone state. Requests are encrypted by
     * the real TLS peer; assertions also check actual decrypted body bytes. */
    switch(p->step++){
    case 0:
        assert(ch==0&&id==6&&n>40);
        request(p,1,7,7,0,0);break;
    case 1:
        assert(ch==1&&(flags&4)&&id==8&&n==2&&!memcmp(body,zero,2));
        request(p,1,3,0x8002,0,0);break;
    case 2:
        assert(ch==1&&id==0x8003&&n==2&&!memcmp(body,zero,2));
        request(p,0,3,0x0b,zero,2);break;
    case 3:
        assert(ch==0&&id==0x0c&&n==2&&!memcmp(body,zero,2));
        request(p,3,7,7,0,0);break;
    case 4:
        assert(ch==3&&(flags&4)&&id==8&&n==2&&!memcmp(body,zero,2));
        request(p,3,3,0x8007,native,2);break;
    case 5:
        assert(ch==3&&id==0x8008&&n>=2&&body[0]==8&&body[1]==2);
        assert(cicaa_projection()==0);
        cicaa_project(); /* HMI requests projection back after an overlay. */
        break;
    case 6:
        assert(ch==3&&id==0x8008&&n>=2&&body[0]==8&&body[1]==1);
        assert(cicaa_projection()==1);
        request(p,0,3,0x0f,0,0);break;
    case 7:
        assert(ch==0&&id==0x10&&n==0);break;
    default:abort();
    }
}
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
    assert(n>=6&&(((int)b[2]<<8)|b[3])==n-4);
    if(b[1]&8){
        unsigned char msg[20000];
        assert(p->auth&&p->il+(size_t)n-4<=sizeof p->in);
        memcpy(p->in+p->il,b+4,(size_t)n-4);p->il+=(size_t)n-4;
        r=mbedtls_ssl_read(&p->ssl,msg,sizeof msg);
        assert(r>=2);
        response(p,b[0],b[1],((unsigned)msg[0]<<8)|msg[1],msg+2,(size_t)r-2);
        return n;
    }
    assert(b[0]==0);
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
    }else if(id==4){assert(p->tls);p->auth=1;request(p,0,3,5,0,0);}
    else abort();
    return n;
}
static int recv_frame(void *u,unsigned char *b,int n,int timeout)
{
    struct phone *p=u;size_t k;(void)timeout;
    if(!p->ol)return -1;
    k=p->ol<(size_t)n?p->ol:(size_t)n;
    if(k>37)k=37; /* deliberately fragment transport reads */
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
    assert(aa_session(&t,&pki,logfn,status,summary,sizeof summary)==5);
    assert(p.version&&p.tls&&p.auth&&p.step==8);
    printf("real AA core: version, TLS 1.2, AUTH_COMPLETE, encrypted discovery, input/video channel open, binding, ping, focus exit/return and shutdown passed (%s)\n",summary);
    mbedtls_ssl_free(&p.ssl);mbedtls_ssl_config_free(&cfg);mbedtls_pk_free(&key);
    mbedtls_x509_crt_free(&crt);mbedtls_ctr_drbg_free(&drbg);mbedtls_entropy_free(&entropy);
    free(cert);free(priv);return 0;
}
