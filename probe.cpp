// Reads the same bytes through each libarchive open function, from a pipe and from a file
#include <archive.h>
#include <archive_entry.h>
#include <fcntl.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#define read _read
#define write _write
#define close _close
#define open _open
#define fdopen _fdopen
#else
#include <unistd.h>
#define O_BINARY 0
#endif

struct Own { int fd; char buf[16384]; };
static la_ssize_t ownRead(archive*, void* p, const void** b) {
    auto o = static_cast<Own*>(p);
    *b = o->buf;
    return read(o->fd, o->buf, sizeof(o->buf));
}
static int ownClose(archive*, void*) { return ARCHIVE_OK; }

int main() {
    printf("%s\n", archive_version_string());
    int bad = 0;
    for (const char* source : { "pipe", "file" })
    for (const char* method : { "fd", "FILE", "callback" })
    for (size_t size : { 5, 1000, 16384, 40000, 131072, 400000 }) {
        std::string data;
        for (size_t i = 0; data.size() < size; ++i)
            data += "int a" + std::to_string(i) + ";\n";
        data.resize(size);

        int fds[2] = { -1, -1 };
        std::thread writer;
        if (!strcmp(source, "pipe")) {
#ifdef _WIN32
            // same calls as srcml_pipe.cpp
            HANDLE r, w;
            CreatePipe(&r, &w, nullptr, 0);
            fds[1] = _open_osfhandle((intptr_t) w, 0);
            fds[0] = _open_osfhandle((intptr_t) r, _O_RDONLY);
#else
            if (pipe(fds)) return 2;
#endif
            writer = std::thread([&] {
                for (size_t n = 0; n < data.size();) {
                    auto c = write(fds[1], data.data() + n, (unsigned) (data.size() - n < 8192 ? data.size() - n : 8192));
                    if (c <= 0) break;
                    n += (size_t) c;
                }
                close(fds[1]);
            });
        } else {
            FILE* f = fopen("probe.dat", "wb");
            fwrite(data.data(), 1, data.size(), f);
            fclose(f);
            fds[0] = open("probe.dat", O_RDONLY | O_BINARY);
        }

        // same formats as stdin_libarchive.cpp
        archive* a = archive_read_new();
        archive_read_support_format_ar(a);
        archive_read_support_format_cpio(a);
        archive_read_support_format_gnutar(a);
        archive_read_support_format_iso9660(a);
        archive_read_support_format_tar(a);
        archive_read_support_format_xar(a);
        archive_read_support_format_zip(a);
        archive_read_support_format_raw(a);
        archive_read_support_format_empty(a);
        archive_read_support_format_7zip(a);
        archive_read_support_format_cab(a);
        archive_read_support_format_lha(a);
        archive_read_support_format_rar(a);
        archive_read_support_filter_all(a);

        Own own{ fds[0], {} };
        FILE* f = nullptr;
        int status;
        if (!strcmp(method, "fd"))
            status = archive_read_open_fd(a, fds[0], 16384);
        else if (!strcmp(method, "FILE"))
            status = archive_read_open_FILE(a, f = fdopen(fds[0], "r"));
        else
            status = archive_read_open(a, &own, nullptr, ownRead, ownClose);

        std::string got;
        archive_entry* e;
        int header = status == ARCHIVE_OK ? archive_read_next_header(a, &e) : status;
        if (header == ARCHIVE_OK) {
            char buf[8192];
            la_ssize_t n;
            while ((n = archive_read_data(a, buf, sizeof(buf))) > 0)
                got.append(buf, (size_t) n);
        }
        const char* error = archive_error_string(a);
        bool ok = got == data;
        bad += !ok;
        size_t skipped = got.empty() ? std::string::npos : data.find(got);
        printf("%-4s %-4s %-8s %6zu bytes: read %6zu", ok ? "ok" : "BAD", source, method, size, got.size());
        if (!ok)
            printf(", open %d header %d format %s, starts at byte %lld, error %s", status, header,
                archive_format_name(a) ? archive_format_name(a) : "none", (long long) skipped, error ? error : "none");
        printf("\n");
        archive_read_free(a);
        // closing the read end unblocks the writer if not all was read
        if (f) fclose(f); else close(fds[0]);
        if (writer.joinable()) writer.join();
    }
    printf("RESULT %d bad\n", bad);
    return 0;
}
