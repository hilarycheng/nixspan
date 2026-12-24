#include <openssl/ssl.h>
#include <openssl/rand.h>
#include <openssl/err.h>
#include <stdio.h>
#include <string.h>

#define CHECK(e) do{if(!(e)){fprintf(stderr,"TLS line %d\n",__LINE__); ERR_print_errors_fp(stderr);return 1;}}while(0)
static int step(SSL *ssl)
{
    if(SSL_is_init_finished(ssl)) return 1;
    int rc=SSL_do_handshake(ssl);
    if(rc==1) return 1;
    int error=SSL_get_error(ssl,rc);
    return error==SSL_ERROR_WANT_READ || error==SSL_ERROR_WANT_WRITE;
}

int main(int argc,char **argv)
{
    unsigned char bytes[32];
    CHECK(RAND_bytes(bytes,sizeof bytes)==1);
    SSL_CTX *client=SSL_CTX_new(TLS_client_method()),*server=SSL_CTX_new(TLS_server_method());
    CHECK(client && server);
    SSL_CTX_set_verify(client,SSL_VERIFY_PEER,NULL);
    CHECK(SSL_CTX_load_verify_locations(client,"cert.pem",NULL));
    CHECK(SSL_CTX_use_certificate_file(server,"cert.pem",SSL_FILETYPE_PEM));
    CHECK(SSL_CTX_use_PrivateKey_file(server,"key.pem",SSL_FILETYPE_PEM));
    SSL *c=SSL_new(client),*s=SSL_new(server);
    BIO *incoming,*outgoing;
    CHECK(c && s && BIO_new_bio_pair(&incoming,0,&outgoing,0));
    SSL_set_bio(c,incoming,incoming);
    SSL_set_bio(s,outgoing,outgoing);
    SSL_set_connect_state(c);
    SSL_set_accept_state(s);
    CHECK(SSL_set1_host(c,argc>1?argv[1]:"localhost"));
    for(int i=0;i<32 && !(SSL_is_init_finished(c) && SSL_is_init_finished(s));i++){
        if(!step(c)){
            CHECK(argc>1 && SSL_get_verify_result(c)==X509_V_ERR_HOSTNAME_MISMATCH);
            puts("PASS hostname mismatch rejected");
            SSL_free(c);
            SSL_free(s);
            SSL_CTX_free(client);
            SSL_CTX_free(server);
            return 0;
        }
        CHECK(step(s));
    }
    CHECK(SSL_is_init_finished(c) && SSL_is_init_finished(s));
    CHECK(argc==1 && SSL_get_verify_result(c)==X509_V_OK);
    CHECK(SSL_write(c,"test",4)==4);
    CHECK(SSL_read(s,bytes,sizeof bytes)==4 && !memcmp(bytes,"test",4));
    printf("PASS %s\n",SSL_get_version(c));
    SSL_free(c);
    SSL_free(s);
    SSL_CTX_free(client);
    SSL_CTX_free(server);
    return 0;
}
