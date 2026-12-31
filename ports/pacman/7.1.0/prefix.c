/* Nixspan offline, single-user frontend policy for the upstream CLI. */
#include <alpm.h>
#include <archive.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "conf.h"

static const unsigned char repository_key[] = {
#embed <repository-key.bin>
};
static const unsigned char repository_config[] = {
#embed <repository-config.bin>
};
_Static_assert(sizeof repository_key == 32, "Expected an Ed25519 public key");
_Static_assert(sizeof repository_config > 0, "Empty offline configuration");

#define REPO "file:///repo/"
#define DATABASE "nixspan.db"
#define SYNCFILE DBPATH "sync/" DATABASE
#define MAX_ITEM 180

int nx_pacman_main(int, char **);
int needs_root(void);

/* Archive warnings can mean a failed CreateFile or unlink on Windows.
   Never count that entry as a successful installation. */
int nx_extract(struct archive *a, struct archive_entry *entry, struct archive *writer)
{
    int result = archive_read_extract2(a, entry, writer);
    return result == ARCHIVE_WARN ? ARCHIVE_FAILED : result;
}

static int check_installed(alpm_pkg_t *package)
{
    alpm_filelist_t *list = alpm_pkg_get_files(package);
    if(!list) return -1;
    for(size_t i = 0; i < list->count; ++i) {
        const char *name = list->files[i].name;
        size_t n = strlen(name);
        char path[4096];
        if(!n || n + 2 > sizeof path) return -1;
        if(name[n-1] == '/') continue;
        path[0] = '/';
        memcpy(path + 1, name, n + 1);
        if(nixspan_check_replace(path) && errno != ENOENT) {
            fprintf(stderr, "error: cannot replace %s (%s)\n", path, strerror(errno));
            return -1;
        }
    }
    return 0;
}

int nx_commit(alpm_handle_t *handle, alpm_list_t **data)
{
    alpm_db_t *local = alpm_get_localdb(handle);
    for(alpm_list_t *p = alpm_trans_get_remove(handle); p; p = p->next)
        if(check_installed(p->data)) return -1;
    for(alpm_list_t *p = alpm_trans_get_add(handle); p; p = p->next) {
        alpm_pkg_t *old = alpm_db_get_pkg(local, alpm_pkg_get_name(p->data));
        if(old && check_installed(old)) return -1;
    }
    return alpm_trans_commit(handle, data);
}

static int config_fd = -1, database_fd = -1;
static void release_inputs(void)
{
    if(config_fd >= 0) close(config_fd);
    if(database_fd >= 0) close(database_fd);
    config_fd = database_fd = -1;
}

static int read_exact(int fd, unsigned char *out, size_t count)
{
    while(count) {
        ssize_t n = read(fd, out, count);
        if(n <= 0) return -1;
        count -= n;
        out += n;
    }
    unsigned char extra;
    return read(fd, &extra, 1) == 0 ? 0 : -1;
}

static int verify(const char *name, const unsigned char digest[32])
{
    static const char digits[] = "0123456789abcdef";
    char path[96] = "/repo/proofs/";
    size_t used = strlen(path);
    for(unsigned i = 0; i < 32; ++i) {
        path[used++] = digits[digest[i] >> 4];
        path[used++] = digits[digest[i] & 15];
    }
    strcpy(path + used, ".sig");
    int fd = nixspan_open_pinned(path);
    if(fd < 0) return -1;
    unsigned char sig[64];
    int error = read_exact(fd, sig, sizeof sig);
    close(fd);
    if(error) return -1;

    unsigned char msg[256] = "nixspan-v1";
    size_t n = sizeof "nixspan-v1", length = strlen(name) + 1;
    if(length > sizeof msg - n - 32) return -1;
    memcpy(msg + n, name, length);
    memcpy(msg + n + length, digest, 32);
    EVP_PKEY *key = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL,
            repository_key, sizeof repository_key);
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    int valid = key && ctx && EVP_DigestVerifyInit(ctx, NULL, NULL, NULL, key) == 1 &&
        EVP_DigestVerify(ctx, sig, sizeof sig, msg, n + length + 32) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(key);
    return valid ? 0 : -1;
}

/* Hash exactly the bytes copied, including compressed headers and trailers. */
static int authenticate(int in, int out, const char *name)
{
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    unsigned char buffer[16384], digest[32];
    int result = -1;
    if(!ctx || EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) != 1) goto done;
    for(;;) {
        ssize_t count = read(in, buffer, sizeof buffer);
        if(count < 0) goto done;
        if(!count) break;
        if(EVP_DigestUpdate(ctx, buffer, count) != 1) goto done;
        if(out >= 0) {
            for(ssize_t i = 0; i < count;) {
                ssize_t written = write(out, buffer + i, count - i);
                if(written <= 0) goto done;
                i += written;
            }
        }
    }
    if(EVP_DigestFinal_ex(ctx, digest, NULL) == 1) result = verify(name, digest);
done:
    EVP_MD_CTX_free(ctx);
    if(result) fprintf(stderr, "error: unable to authenticate %s\n", name);
    return result;
}

static int fetch_local(void *ctx, const char *url, const char *dir, int force)
{
    (void)ctx;
    (void)force;
    if(strncmp(url, REPO, sizeof REPO - 1)) return -1;
    const char *name = url + sizeof REPO - 1;
    size_t n = strlen(name);
    if(!n || n > MAX_ITEM || name[0] == '.' || strstr(name, "..") ||
       strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789-_.+") != n) return -1;
    char temp[512], dest[512];
    if(strlen(dir) + MAX_ITEM + 2 > sizeof dest) return -1;
    snprintf(temp, sizeof temp, "%s/.nixspan-XXXXXX", dir);
    snprintf(dest, sizeof dest, "%s/%s", dir, name);
    int in = nixspan_open_pinned(url + sizeof "file://" - 1);
    if(in < 0) return -1;
    int out = mkstemp(temp);
    int error = out < 0 || authenticate(in, out, name);
    close(in);
    if(out < 0) return -1;
    if(!error && fsync(out)) error = 1;
    if(close(out)) error = 1;
    if(!error && rename(temp, dest) == 0) return 0;
    unlink(temp);
    return -1;
}

/* Only the upstream CLI's preflight decision is target-specific. Its
   transaction logging still uses the original operation classification. */
int nx_requires_privilege(void)
{
    if(!needs_root()) return 0;
    if(config->handle || config_fd < 0) return 1;
    return config->op != PM_OP_SYNC && config->op != PM_OP_REMOVE;
}

int nx_parse_config(const char *file)
{
    if(strcmp(file, CONFFILE)) return 1;
    database_fd = nixspan_open_pinned(SYNCFILE);
    if(database_fd >= 0) {
        if(authenticate(database_fd, -1, DATABASE)) return 1;
        if(config->op_s_sync) {
            close(database_fd);
            database_fd = -1;
        }
    } else if(errno != ENOENT) return 1;
    if(parseconfig(file)) return 1;
    config->flags |= ALPM_TRANS_FLAG_NOHOOKS | ALPM_TRANS_FLAG_NOSCRIPTLET;
    return alpm_option_set_fetchcb(config->handle, fetch_local, NULL) != 0;
}

static int allowed(const char *arg)
{
    static const char *const options[] = {
        "--help", "--debug", "--version", "--query", "--sync", "--remove", "--needed",
        "--noconfirm", "--refresh", "--sysupgrade", "--quiet", "--verbose",
        "--noprogressbar", "--list", "--info", "--owns", "--search"
    };
    if(*arg != '-') return 1;
    if(arg[1] != '-') return arg[1] && !arg[1 + strspn(arg + 1, "QSRVhviolsqynu")];
    for(size_t i = 0; i < sizeof options / sizeof *options; i++)
        if(!strcmp(arg, options[i])) return 1;
    return 0;
}

int main(int argc, char **argv)
{
    unsigned char config_bytes[sizeof repository_config];
    for(int i = 1; i < argc; i++) {
        if(!allowed(argv[i])) {
            fputs("error: unsupported option for Nixspan offline packages\n", stderr);
            return 1;
        }
    }
    if(!getuid() || nixspan_enter_user_prefix() || atexit(release_inputs)) {
        fputs("error: pacman requires a user-owned Nixspan installation\n", stderr);
        return 1;
    }
    config_fd = nixspan_open_pinned(CONFFILE);
    if(config_fd < 0 || read_exact(config_fd, config_bytes, sizeof config_bytes) ||
            memcmp(config_bytes, repository_config, sizeof config_bytes)) {
        fputs("error: expected the Nixspan offline configuration\n", stderr);
        return 1;
    }
    return nx_pacman_main(argc, argv);
}
