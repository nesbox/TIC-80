/* The exported zip's entries carry a Unix mode: unzip takes the file mode
 * from the entry's external attributes, and a zero attribute made the exported
 * index.html and cart.tic mode 0000 (#3044).
 *
 * Target zip-test in cmake/tests.cmake; `ctest -R zip-test` runs it.
 */
#include "zip.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static unsigned read32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

int main(void)
{
    char dir[] = "/tmp/tic80-zip-XXXXXX";
    assert(mkdtemp(dir));

    char path[256];
    snprintf(path, sizeof path, "%s/test.zip", dir);

    struct zip_t* zip = zip_open(path, ZIP_DEFAULT_COMPRESSION_LEVEL, 'w');
    assert(zip);
    assert(zip_entry_open(zip, "index.html") == 0);
    assert(zip_entry_write(zip, "hello", 5) == 0);
    assert(zip_entry_close(zip) == 0);
    zip_close(zip);

    FILE* file = fopen(path, "rb");
    assert(file);

    static unsigned char data[64 * 1024];
    const size_t size = fread(data, 1, sizeof data, file);
    fclose(file);
    assert(size > 0);

    // The central directory header is PK\1\2; its external attributes sit at +38.
    unsigned mode = 0;
    for(size_t i = 0; i + 46 <= size; i++)
    {
        static const unsigned char Sig[] = {'P', 'K', 1, 2};

        if(memcmp(data + i, Sig, sizeof Sig) == 0)
        {
            const unsigned attr = read32(data + i + 38);
            mode = (attr >> 16) & 0777;
            break;
        }
    }

    remove(path);
    rmdir(dir);

    assert(mode == 0644);

    puts("zip ok");
    return 0;
}
