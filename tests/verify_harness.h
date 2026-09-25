// SPDX-License-Identifier: GPL-2.0-only
// Host I/O stubs for extracted, unmodified drive routines.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>
using BYTE=uint8_t; using UINT=uint16_t; using FRESULT=int; using hexstatus_t=int;
constexpr int FR_OK=0, FR_NO_FILE=4, FR_DENIED=7;
constexpr int HEXSTAT_SUCCESS=0, HEXSTAT_NOT_FOUND=3, HEXSTAT_DEVICE_ERR=6,
 HEXSTAT_TOO_LONG=8, HEXSTAT_UNSUPP_CMD=13, HEXSTAT_EOF=7, HEXSTAT_BUF_SIZE_ERR=12, HEXSTAT_DATA_ERR=16, HEXSTAT_VERIFY_ERR=24;
constexpr int HEXERR_SUCCESS=0, FALSE=0, TRUE=1;
constexpr int FILEATTR_DISPLAY=8, FILEATTR_CATALOG=16, FILEATTR_RELATIVE=32;
constexpr int LUN_RAW=254, LUN_CMD=255, BUFSIZE=255;
struct FIL { std::vector<uint8_t> bytes; uint32_t fptr=0, fsize=0; };
struct file_t { FIL fp; uint8_t attr=0; } file;
struct pab_t { uint8_t dev=100,cmd=3,lun=1; uint16_t record=0,buflen=80,datalen=0; };
uint8_t buffer[BUFSIZE+1], _cmd_lun=255, fs_initialized=1;
struct { uint8_t drv_dev=100; } _config;
void drv_write_cmd(pab_t*,uint8_t*) { throw std::runtime_error("command write not modeled"); }
std::vector<uint8_t> received, sent;
size_t received_pos=0;
int read_calls=0, seek_calls=0, fail_read=0, short_read=0, fail_seek=0;
int abort_receive=-1, replies=0;
bool bus_released=false, present=true;
file_t file_b;
int final_status=-1, announced=-1;
unsigned guard_count=0;
void guard() { if (++guard_count>200000) throw std::runtime_error("I/O loop guard"); }
void debug_puts_P(const char*) {}
void debug_putc(char) {}
void debug_trace(void*,int,int) {}
file_t* find_lun(uint8_t lun) { return !present ? nullptr : (lun==2 ? &file_b : &file); }
FRESULT f_read(FIL* f,void* p,UINT n,UINT* count) {
 guard(); ++read_calls; if(read_calls==fail_read) { *count=0; return 1; }
 if(read_calls==short_read) { *count=0; return FR_OK; }
 *count=static_cast<UINT>(std::min<size_t>(n,f->bytes.size()-std::min<size_t>(f->fptr,f->bytes.size())));
 if (*count) std::memcpy(p,f->bytes.data()+f->fptr,*count);
 f->fptr+=*count; return FR_OK;
}
FRESULT f_lseek(FIL* f,uint32_t pos) { guard(); if(++seek_calls==fail_seek) return 1; f->fptr=pos; return FR_OK; }
FRESULT f_write(FIL* f,const void* p,UINT n,UINT* count) {
 guard(); if(f->fptr+n>f->bytes.size()) f->bytes.resize(f->fptr+n);
 std::memcpy(f->bytes.data()+f->fptr,p,n); f->fptr+=n;
 f->fsize=f->bytes.size(); *count=n; return FR_OK;
}
int hex_send_word(uint16_t n) { announced=n; return HEXERR_SUCCESS; }
int hex_send_byte(uint8_t b) { sent.push_back(b); return HEXERR_SUCCESS; }
void hex_finish() { if (!sent.empty()) { final_status=sent.back();sent.pop_back(); } }
void hex_send_final_response(int rc) { ++replies;final_status=rc; }
void hex_release_bus() { bus_released=true; }
int hex_get_data(uint8_t* p,uint16_t n) {
 guard(); if(abort_receive>=0 && received_pos+n>static_cast<size_t>(abort_receive)) { received_pos=abort_receive; return HEXSTAT_DATA_ERR; }
 if(received_pos+n>received.size()) throw std::runtime_error("over-read host payload");
 std::memcpy(p,received.data()+received_pos,n); received_pos+=n;return HEXSTAT_SUCCESS;
}
void hex_eat_it(uint16_t n,int rc) {
 if(received_pos+n>received.size()) throw std::runtime_error("bad drain length");
 received_pos+=n;hex_send_final_response(rc);
}
int fresult2hexstatus(int rc) { return rc==FR_OK?0:6; }
void hex_read_status() { throw std::runtime_error("command channel not modeled"); }
void hex_read_catalog_pgm(file_t*) { throw std::runtime_error("catalog not modeled"); }
void hex_read_catalog_txt(file_t*) { throw std::runtime_error("catalog not modeled"); }
void reset(const std::vector<uint8_t>& data) {
 read_calls=seek_calls=fail_read=short_read=fail_seek=replies=0;
 abort_receive=-1;bus_released=false;present=true;fs_initialized=1;
 file.fp.bytes=data;file.fp.fsize=data.size();file.fp.fptr=0;file.attr=0;
 received.clear();received_pos=0;sent.clear();final_status=-1;announced=-1;guard_count=0;
}
void require(bool value,const char* msg) { if(!value) throw std::runtime_error(msg); }
