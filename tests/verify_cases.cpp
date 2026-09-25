// SPDX-License-Identifier: GPL-2.0-only
// Included after actual drive.cpp functions by test_verify.py.
std::vector<uint8_t> bytes(const char* s) {
 return std::vector<uint8_t>(s,s+std::strlen(s));
}
void setup(const std::vector<uint8_t>& data, bool display=true) {
 reset(data); file.attr=display ? FILEATTR_DISPLAY : 0;
}
void check_verify(const std::vector<uint8_t>& payload, int expected,
                  uint8_t lun=1) {
 pab_t p; p.lun=lun;p.cmd=12;p.datalen=payload.size();
 received=payload;received_pos=0;final_status=-1;replies=0;
 drv_verify(&p);
 require(final_status==expected,"unexpected VERIFY status");
 require(received_pos==payload.size(),"payload not fully consumed");
 require(replies==1,"expected one response");
}
void pass(const char* name) { std::cout<<name<<std::endl; }
int main() {
 try {
  // Store real captured WRITE payloads using the actual upstream writer.
  setup({});pab_t p;p.cmd=4;
  for(const auto& r:beep) {
   received=r;received_pos=0;p.datalen=r.size();drv_write(&p);
   require(final_status==0 && received_pos==r.size(),"captured WRITE");
  }
  require(file.fp.bytes.size()==283,"captured representation changed");
  auto saved=file.fp.bytes;
  file.fp.fptr=0;p.cmd=3;p.buflen=5458;
  for(const auto& r:beep) {
   sent.clear();drv_read(&p);
   require(final_status==0 && announced==r.size() && sent==r,"captured READ");
  }
  sent.clear();drv_read(&p);require(final_status==7,"READ EOF");
  pass("captured_beep_write_read_five_exact_records_and_eof");
  file.fp.fptr=0;
  if(BASELINE) {
   check_verify(beep[0],12);
   require(file.fp.fptr==0,"baseline position");
   pass("unmodified_matching_first_record_rejected_with_12");
   return 0;
  }
  for(const auto& r:beep) check_verify(r,0);
  require(file.fp.fptr==saved.size(),"VERIFY did not skip all delimiters");
  check_verify({},7);pass("captured_beep_five_record_verifies_and_eof");

  setup(saved);check_verify(beep[0],0);
  auto changed=beep[1];changed[0]^=1;check_verify(changed,24);
  for(size_t i=2;i<beep.size();++i) check_verify(beep[i],0);
  require(file.fp.fptr==saved.size(),"mismatch alignment");
  pass("changed_second_record_rejected_next_records_stay_aligned");

  setup(bytes("ABC\r\nDEF\r\n"));check_verify(bytes("AB"),24);
  require(file.fp.fptr==0,"short request changed position");
  check_verify(bytes("ABCD"),24);require(file.fp.fptr==0,"long request position");
  check_verify(bytes("ABC"),0);check_verify(bytes("DEF"),0);
  pass("length_mismatches_drained_without_advancing_record");

  setup(bytes("ABC\nDEF\r\nGHI"));
  for(auto s:{"ABC","DEF","GHI"}) check_verify(bytes(s),0);
  check_verify(bytes("X"),7);pass("lf_crlf_unterminated_final_record_and_eof");
  setup(bytes("\r\nX\r\n"));check_verify({},0);check_verify(bytes("X"),0);
  setup({});check_verify({},7);pass("empty_display_record_distinguished_from_empty_file");
  setup(bytes("A\"B\r\nC\"D\r\nZ\n"));
  check_verify(bytes("A\"B\r\nC\"D"),0);check_verify(bytes("Z"),0);
  pass("quoted_newlines_preserved_as_payload");
  setup(bytes("A\"\"B\r\n"));check_verify(bytes("A\"\"B"),0);
  pass("paired_quotes_preserved");
  setup(bytes("A\rB\n"));check_verify(bytes("AB"),16);
  setup(bytes("A\r"));check_verify(bytes("A"),16);
  pass("unsupported_bare_cr_rejected_instead_of_false_success");

  std::vector<uint8_t> data(400,'A');
  setup(data,false);check_verify(data,0,0);
  setup(data,false);changed=data;changed[300]^=1;check_verify(changed,24,0);
  setup(data,false);check_verify(std::vector<uint8_t>(80,'A'),12,0);
  pass("basic_raw_lun0_whole_file_match_mismatch_and_length_contract");
  setup(data);check_verify(data,0,254);
  setup(data,false);check_verify(data,0,1);
  setup(data);file.attr|=FILEATTR_RELATIVE;
  check_verify(std::vector<uint8_t>(80,'A'),12);
  pass("raw254_internal_and_relative_keep_whole_file_contract");
  setup(data,false);file.fp.fptr=data.size();check_verify(data,16,0);
  pass("raw_short_read_returns_error_without_infinite_loop");

  setup(bytes("A\n"));present=false;check_verify(bytes("A"),3);
  setup(bytes("A\n"));fs_initialized=0;check_verify(bytes("A"),6);
  setup(bytes("A\n"));file.attr|=FILEATTR_CATALOG;check_verify(bytes("A"),13);
  pass("missing_lun_unmounted_card_catalog_drain_and_report_errors");

  setup(bytes("A\n"));fail_read=1;check_verify(bytes("A"),6);
  setup(bytes("A\n"));short_read=1;check_verify(bytes("A"),16);
  setup(bytes("A\n"));fail_seek=1;check_verify(bytes("A"),6);
  setup(bytes("A\n"));fail_seek=2;check_verify(bytes("A"),6);
  pass("scan_read_short_read_restore_and_final_seek_faults");

  auto large=data;large.push_back(13);large.push_back(10);
  setup(large);fail_read=large.size()+1;check_verify(data,6);
  setup(large);short_read=large.size()+2;check_verify(data,16);
  pass("comparison_io_faults_drain_only_remaining_host_bytes");
  setup(large);changed=data;changed[0]='B';check_verify(changed,24);
  require(file.fp.fptr==large.size(),"multi-chunk mismatch not consumed");
  pass("multi_chunk_display_mismatch_consumes_record_and_delimiter");

  setup(large);abort_receive=17;
  p.cmd=12;p.lun=1;p.datalen=data.size();received=data;
  drv_verify(&p);
  require(bus_released && replies==0 && received_pos==17,"aborted transfer recovery");
  pass("partial_bus_receive_releases_without_duplicate_drain_or_reply");

  std::vector<uint8_t> offset(65540,'X');auto tail=bytes("A\r\n");
  offset.insert(offset.end(),tail.begin(),tail.end());
  setup(offset);file.fp.fptr=65540;check_verify(bytes("A"),0);
  require(file.fp.fptr==65543,"32-bit file position");
  pass("display_record_beyond_64k_uses_full_file_position");
  std::vector<uint8_t> max(65535,'A');large=max;large.push_back(10);
  setup(large);check_verify(max,0);
  large.insert(large.begin(),'A');setup(large);check_verify(bytes("A"),8);
  pass("maximum_16bit_payload_and_oversize_record_guard");

  setup(bytes("ONE\nTWO\n"));file_b.fp.bytes=bytes("OTHER\n");
  file_b.fp.fsize=file_b.fp.bytes.size();file_b.fp.fptr=0;file_b.attr=FILEATTR_DISPLAY;
  check_verify(bytes("ONE"),0,1);check_verify(bytes("OTHER"),0,2);
  check_verify(bytes("TWO"),0,1);
  pass("interleaved_luns_keep_independent_record_positions");
 } catch(const std::exception& e) { std::cerr<<e.what()<<std::endl;return 1; }
}
