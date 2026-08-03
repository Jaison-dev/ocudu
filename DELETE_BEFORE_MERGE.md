------------------------------------------------------------------------------------------
DONE
------------------------------------------------------------------------------------------
* Tested with 1GB huge page (3 reserved) - gNB logs, ping and iperf3 - all fine
  Log (from gNB):
    Alloc: 2147483648 bytes at 0x75b700000000
    [MEMPOOL-HP] Called fixed_size_memory_block_pool C-tor
    ...
    [MEMPOOL-HP] Called fixed_size_memory_block_pool D-tor
    Dealloc: 2147483648 bytes at 0x75b700000000

  cat /proc/meminfo:
    HugePages_Total:       3
    HugePages_Free:        1

  Upon Ctrl + C HugePages_Free return to 3.

  Result from iperf3:
    [ ID] Interval           Transfer     Bitrate         Retr
    [  5]   0.00-10.00  sec  8.25 MBytes  6.92 Mbits/sec   39             sender
    [  5]   0.00-10.48  sec  7.38 MBytes  5.90 Mbits/sec                  receiver

* Tested with 2MB huge page (0 reserved)
  Log (from gNB):
    OCUDU ERROR: Failed to map to huge page(s)
    ... <gNB exits> ...

* Tested with 2MB huge page (2048 reserved)
  Log (from gNB):
    Alloc: 2147483648 bytes at 0x7d4b30000000
    [MEMPOOL-HP] Called fixed_size_memory_block_pool C-tor
    ...
    [MEMPOOL-HP] Called fixed_size_memory_block_pool D-tor
    Dealloc: 2147483648 bytes at 0x7d4b30000000

  cat /proc/meminfo:
    HugePages_Total:    2048
    HugePages_Free:     1024

  Upon Ctrl + C HugePages_Free return to 2048.

  Result from iperf3:
    [ ID] Interval           Transfer     Bitrate         Retr
    [  5]   0.00-10.00  sec  8.62 MBytes  7.23 Mbits/sec   37             sender
    [  5]   0.00-10.44  sec  7.38 MBytes  5.93 Mbits/sec                  receiver

------------------------------------------------------------------------------------------
TODO
------------------------------------------------------------------------------------------
* perf test (AMD Ryzen Zen4)
  sudo perf stat -e cycles,instructions,ls_l1_d_tlb_miss.all,ls_l1_d_tlb_miss.all_l2_miss ./gnb -c gnb_zmq_10MHz.yaml

  sudo GLIBC_TUNABLES=glibc.malloc.hugetlb=2 perf stat -e cycles,instructions,ls_l1_d_tlb_miss.all,ls_l1_d_tlb_miss.all_l2_miss ./gnb -c gnb_zmq_10MHz.yaml

Huge Page Allocator, w/o MAP_POPULATE flag (298186298/31,191266000 = 9559929 ls_l1_d_tlb_miss.all/s):
 Performance counter stats for './gnb -c gnb_zmq_10MHz.yaml':

      206911771618      cycles                                                                
      241479856250      instructions                     #    1,17  insn per cycle            
         298186298      ls_l1_d_tlb_miss.all                                                  
          76713055      ls_l1_d_tlb_miss.all_l2_miss                                          

      30,029670009 seconds time elapsed

      31,191266000 seconds user
      24,307180000 seconds sys

Huge Page Allocator, with MAP_POPULATE flag (273857554/28,932404000 = 9465426 ls_l1_d_tlb_miss.all/s):
 Performance counter stats for './gnb -c gnb_zmq_10MHz.yaml':

      192603373797      cycles                                                                
      232398693604      instructions                     #    1,21  insn per cycle            
         273857554      ls_l1_d_tlb_miss.all                                                  
          69633251      ls_l1_d_tlb_miss.all_l2_miss                                          

      28,285689266 seconds time elapsed

      28,932404000 seconds user
      22,668718000 seconds sys


GLIBC TUNABLES (238146981/32,164056000 = 7404134 ls_l1_d_tlb_miss.all/s):
 Performance counter stats for './gnb -c gnb_zmq_10MHz.yaml':

      228730702112      cycles                                                                
      261331341466      instructions                     #    1,14  insn per cycle            
         238146981      ls_l1_d_tlb_miss.all                                                  
          67682020      ls_l1_d_tlb_miss.all_l2_miss                                          

      33,046498159 seconds time elapsed

      32,164056000 seconds user
      27,268307000 seconds sys


Default (314617125/35,728219000 = 8805844 ls_l1_d_tlb_miss.all/s):
 Performance counter stats for './gnb -c gnb_zmq_10MHz.yaml':

      250193226596      cycles                                                                
      288531611103      instructions                     #    1,15  insn per cycle            
         314617125      ls_l1_d_tlb_miss.all                                                  
          65582107      ls_l1_d_tlb_miss.all_l2_miss                                          

      37,987391451 seconds time elapsed

      35,728219000 seconds user
      30,482819000 seconds sys


* YAML configuration for the huge page size (Default 2MB)
* iperf3 tests


Results from the *ru_dummy* - 10 iterations, manual termination. 



**Huge Page Allocator**
       56245368669      cycles                                                                
       86433733012      instructions                     #    1,54  insn per cycle            
         172140463      ls_l1_d_tlb_miss.all                                                  
          25761505      ls_l1_d_tlb_miss.all_l2_miss                                          

      14,797977599 seconds time elapsed

      13,858023000 seconds user
       3,942868000 seconds sys

          |--------------------DL---------------------|-------------------------------UL-----------------------------
 pci rnti | cqi  ri  mcs  brate   ok  nok  (%)  dl_bs | pusch  rsrp  ri  mcs  brate   ok  nok  (%)    bsr     ta  phr
   1 1234 |  15 1.0   28   593k   44    0   0%    10M |  99.9 -99.9   1   28   606k   37    0   0%  81.9M      0  n/a
   1 1235 |  15 1.0   28   582k   44    0   0%    10M |  99.9 -99.9   1   28   604k   39    0   0%  81.9M      0  n/a
   1 1236 |  15 1.0   28   591k   41    0   0%    10M |  99.9 -99.9   1   28   609k   42    0   0%  81.9M      0  n/a
   1 1237 |  15 1.0   28   581k   39    0   0%    10M |  99.9 -99.9   1   28   607k   37    0   0%  81.9M      0  n/a
   1 1238 |  15 1.0   28   591k   43    0   0%    10M |  99.9 -99.9   1   28   612k   37    0   0%  81.9M      0  n/a
   1 1239 |  15 1.0   28   588k   40    0   0%    10M |  99.9 -99.9   1   28   602k   38    0   0%  81.9M      0  n/a
   1 123a |  15 1.0   28   594k   40    0   0%    10M |  99.9 -99.9   1   28   612k   37    0   0%  81.9M      0  n/a
   1 123b |  15 1.0   28   594k   42    0   0%    10M |  99.9 -99.9   1   28   614k   39    0   0%  81.9M      0  n/a
   1 123c |  15 1.0   28   585k   42    0   0%    10M |  99.9 -99.9   1   28   617k   35    0   0%  81.9M      0  n/a
   1 123d |  15 1.0   28   594k   41    0   0%    10M |  99.9 -99.9   1   28   612k   39    0   0%  81.9M      0  n/a



**GLIBC TUNABLES**
       69011654733      cycles                                                                
      105021755871      instructions                     #    1,52  insn per cycle            
         130522095      ls_l1_d_tlb_miss.all                                                  
          15317044      ls_l1_d_tlb_miss.all_l2_miss                                          

      17,472803751 seconds time elapsed

      14,636683000 seconds user
       6,391747000 seconds sys

          |--------------------DL---------------------|-------------------------------UL-----------------------------
 pci rnti | cqi  ri  mcs  brate   ok  nok  (%)  dl_bs | pusch  rsrp  ri  mcs  brate   ok  nok  (%)    bsr     ta  phr
   1 1234 |  15 1.0   28   597k   40    0   0%    10M |  99.9 -99.9   1   28   611k   38    0   0%  81.9M      0  n/a
   1 1235 |  15 1.0   28   583k   39    0   0%    10M |  99.9 -99.9   1   28   601k   38    0   0%  81.9M      0  n/a
   1 1236 |  15 1.0   28   592k   39    0   0%    10M |  99.9 -99.9   1   28   609k   37    0   0%  81.9M      0  n/a
   1 1237 |  15 1.0   28   588k   39    0   0%    10M |  99.9 -99.9   1   28   605k   41    0   0%  81.9M      0  n/a
   1 1238 |  15 1.0   28   590k   41    0   0%    10M |  99.9 -99.9   1   28   587k   37    0   0%  81.9M      0  n/a
   1 1239 |  15 1.0   28   595k   41    0   0%    10M |  99.9 -99.9   1   28   608k   36    0   0%  81.9M      0  n/a
   1 123a |  15 1.0   28   581k   39    0   0%    10M |  99.9 -99.9   1   28   613k   37    0   0%  81.9M      0  n/a
   1 123b |  15 1.0   28   602k   43    0   0%    10M |  99.9 -99.9   1   28   623k   38    0   0%  81.9M      0  n/a
   1 123c |  15 1.0   28   584k   43    0   0%    10M |  99.9 -99.9   1   28   615k   37    0   0%  81.9M      0  n/a
   1 123d |  15 1.0   28   594k   40    0   0%    10M |  99.9 -99.9   1   28   613k   36    0   0%  81.9M      0  n/a



**DEFAULT**
       61417113903      cycles                                                                
       93774456860      instructions                     #    1,53  insn per cycle            
         157316303      ls_l1_d_tlb_miss.all                                                  
          25628574      ls_l1_d_tlb_miss.all_l2_miss                                          

      15,324408294 seconds time elapsed

      12,490620000 seconds user
       6,092985000 seconds sys

          |--------------------DL---------------------|-------------------------------UL-----------------------------
 pci rnti | cqi  ri  mcs  brate   ok  nok  (%)  dl_bs | pusch  rsrp  ri  mcs  brate   ok  nok  (%)    bsr     ta  phr
   1 1234 |  15 1.0   28   598k   40    0   0%    10M |  99.9 -99.9   1   28   609k   36    0   0%  81.9M      0  n/a
   1 1235 |  15 1.0   28   594k   42    0   0%    10M |  99.9 -99.9   1   28   613k   36    0   0%  81.9M      0  n/a
   1 1236 |  15 1.0   28   580k   43    0   0%    10M |  99.9 -99.9   1   28   610k   39    0   0%  81.9M      0  n/a
   1 1237 |  15 1.0   28   592k   39    0   0%    10M |  99.9 -99.9   1   28   613k   37    0   0%  81.9M      0  n/a
   1 1238 |  15 1.0   28   593k   44    0   0%    10M |  99.9 -99.9   1   28   610k   39    0   0%  81.9M      0  n/a
   1 1239 |  15 1.0   28   598k   40    0   0%    10M |  99.9 -99.9   1   28   606k   36    0   0%  81.9M      0  n/a
   1 123a |  15 1.0   28   593k   44    0   0%    10M |  99.9 -99.9   1   28   603k   38    0   0%  81.9M      0  n/a



------------------------------------------------------------------------------------------
BUILD
------------------------------------------------------------------------------------------
cd build
cmake ../ -DENABLE_EXPORT=ON -DENABLE_ZEROMQ=ON -DENABLE_HUGE_PAGE_BACKING=ON -DENABLE_HUGE_PAGE_SIZE_1GB=ON --fresh
make -j`nproc`

------------------------------------------------------------------------------------------
MISC
------------------------------------------------------------------------------------------
GLIBC_TUNABLES=glibc.malloc.hugetlb=2 ./memory

Test performance of OCUDU
|---> No HP
|     #
|
|---> 2MB HP
|     echo '1024' | sudo tee -a /sys/devices/system/node/node0/hugepages/hugepages-2048kB/nr_hugepages
|     sudo GLIBC_TUNABLES=glibc.malloc.hugetlb=2 perf stat -e dTLB-load-misses,iTLB-load-misses ./gnb -c gnb_zmq_10MHz.yaml
|
|---> 1GB HP
|     sudo vim /etc/default/grub
|     GRUB_CMDLINE_LINUX_DEFAULT="quiet splash default_hugepagesz=1G hugepagesz=1G hugepages=3"
|     sudo update-grub
|     sudo GLIBC_TUNABLES=glibc.malloc.hugetlb=2 perf stat -e dTLB-load-misses,iTLB-load-misses ./gnb -c gnb_zmq_10MHz.yaml

------------------------------------------------------------------------------------------

Alpine (musl, by default no glibc)

------------------------------------------------------------------------------------------

https://en.cppreference.com/cpp/named_req/Allocator

------------------------------------------------------------------------------------------
