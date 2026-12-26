/* The offline package store accepts only tar, mtree and in-process filters.
 * Do not register libarchive's external decompressor fallbacks. */
#include <archive.h>
int archive_read_support_format_all(struct archive *a)
{
    return archive_read_support_format_tar(a);
}
int archive_read_support_filter_all(struct archive *a)
{
    int r=archive_read_support_filter_none(a);
    return r==ARCHIVE_OK ? archive_read_support_filter_gzip(a) : r;
}
