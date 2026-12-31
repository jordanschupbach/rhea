/* The parts of ELF that are needed for x86-64. */
#ifndef RHEA_ELF_H
#define RHEA_ELF_H
#include <stdint.h>
typedef struct { uint8_t ident[16]; uint16_t type, machine; uint32_t version; uint64_t entry, phoff, shoff; uint32_t flags; uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstrndx; } EHdr;
typedef struct { uint32_t name, type; uint64_t flags, addr, offset, size; uint32_t link, info; uint64_t align, entsize; } EShdr;
typedef struct { uint32_t type, flags; uint64_t offset, vaddr, paddr, filesz, memsz, align; } EPhdr;
typedef struct { uint32_t name; uint8_t info, other; uint16_t shndx; uint64_t value, size; } ESym;
typedef struct { uint64_t offset, info; int64_t add; } ERela;
typedef struct { int64_t tag; uint64_t val; } EDyn;
enum { E_REL = 1, E_DYN = 3, E_X64 = 62 };
enum { SHT_PROGBITS_ = 1, SHT_SYMTAB_, SHT_STRTAB_, SHT_RELA_, SHT_HASH_, SHT_DYNAMIC_, SHT_NOTE_, SHT_NOBITS_, SHT_DYNSYM_ = 11, SHT_INIT_ARRAY_ = 14, SHT_FINI_ARRAY_, SHT_GROUP_ = 17, SHT_VERDEF_ = 0x6ffffffd, SHT_VERNEED_, SHT_VERSYM_ };
enum { SHF_W = 1, SHF_A = 2, SHF_X = 4, SHF_TLS_ = 0x400 };
enum { STB_LOCAL_, STB_GLOBAL_, STB_WEAK_ };
enum { STT_NOTYPE_, STT_OBJECT_, STT_FUNC_, STT_SECTION_, STT_FILE_, STT_COMMON_, STT_TLS_, STT_IFUNC_ = 10 };
enum { SHN_ABS_ = 0xfff1, SHN_COMMON_ = 0xfff2 };
enum { R64 = 1, RPC32 = 2, RPLT32 = 4, RCOPY, RGLOB_DAT, RJUMP_SLOT, RRELATIVE, RGOTPCREL, R32, R32S, RDTPMOD64 = 16, RDTPOFF64, RTPOFF64, RTLSGD, RTLSLD, RDTPOFF32, RGOTTPOFF, RTPOFF32, RPC64, RGOTPCRELX = 41, RREX_GOTPCRELX };
#endif
