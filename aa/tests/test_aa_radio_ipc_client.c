#include "aa_radio_ipc.h"
#include "aa_tcp.h"
#include <assert.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
static int guard(void *u){(void)u;return 1;}
int main(int argc,char **argv)
{
    aa_transport_t t;struct aa_tcp tcp;
    enum aa_wl_error e;
    unsigned char c;
    int ctl,projection;
    assert(argc==3||argc==4);
    ctl=atoi(argv[1]);projection=atoi(argv[2]);
    if(argc==4){
        assert(aa_radio_ipc_bootstrap(ctl,500,guard,NULL,&e)==-1&&e!=AA_WL_OK);
        close(ctl);close(projection);return 0;
    }
    assert(aa_radio_ipc_bootstrap(ctl,4000,guard,NULL,&e)==1&&e==AA_WL_OK);
    close(ctl);
    assert(!aa_tcp_attach(&tcp,projection,1000,&t));
    assert(t.send(t.ctx,(const unsigned char *)"\030",1)==1);
    assert(t.recv(t.ctx,&c,1,1000)==1&&c==23);
    close(projection);
    puts("AA IPC client: bootstrap confirmed, projection data verified");
    return 0;
}
