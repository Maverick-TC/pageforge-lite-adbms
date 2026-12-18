# Exact command-line checks against the values published in the brief and the
# official expected/ files. Registered with CTest (label "cli").
set(_pf_traces ${CMAKE_CURRENT_SOURCE_DIR}/traces)
set(_pf_expected ${CMAKE_CURRENT_SOURCE_DIR}/expected)
set(_pf_check ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli/check_output.cmake)

function(pageforge_cli_test name exe args)
  cmake_parse_arguments(T "FAIL" "LINES;DUMP;EXTRA" "" ${ARGN})
  set(_defs -DEXE=$<TARGET_FILE:${exe}> "-DARGS=${args}")
  if(T_FAIL)
    list(APPEND _defs -DEXPECT_FAIL=TRUE)
  endif()
  if(DEFINED T_LINES)
    list(APPEND _defs "-DEXPECT_LINES=${T_LINES}")
  endif()
  if(DEFINED T_EXTRA)
    list(APPEND _defs "-DEXTRA_REGEX=${T_EXTRA}")
  endif()
  if(DEFINED T_DUMP)
    list(APPEND _defs "-DEXPECT_DUMP=${T_DUMP}")
  endif()
  add_test(NAME ${name} COMMAND ${CMAKE_COMMAND} ${_defs} -P ${_pf_check})
  set_tests_properties(${name} PROPERTIES LABELS cli)
endfunction()

# Gate A: tiny.trace, 3 frames (Table 5 of the brief).
set(_pf_tiny_lru   "lru,3,4,20,17,4,0.1667")
set(_pf_tiny_clock "clock,3,3,21,18,4,0.1250")
set(_pf_tiny_lru2  "lru2,3,9,15,12,3,0.3750")
set(_pf_tiny_arc   "arc,3,6,18,15,4,0.2500")
foreach(_p lru clock lru2 arc)
  if(TARGET sim)
    pageforge_cli_test(cli_tiny_${_p} sim "${_pf_traces}/tiny.trace|3|${_p}" LINES "${_pf_tiny_${_p}}")
  endif()
endforeach()

# Input validation: errors go to stderr, exit code non-zero, stdout empty.
pageforge_cli_test(cli_sim_bad_policy sim "${_pf_traces}/tiny.trace|3|fifo" FAIL)
pageforge_cli_test(cli_sim_upper_policy sim "${_pf_traces}/tiny.trace|3|LRU" FAIL)
pageforge_cli_test(cli_sim_zero_frames sim "${_pf_traces}/tiny.trace|0|lru" FAIL)
pageforge_cli_test(cli_sim_bad_frames sim "${_pf_traces}/tiny.trace|3x|lru" FAIL)
pageforge_cli_test(cli_sim_missing_file sim "${_pf_traces}/no_such.trace|3|lru" FAIL)
pageforge_cli_test(cli_sim_malformed sim "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/malformed.trace|3|lru" FAIL)
pageforge_cli_test(cli_sim_arg_count sim "${_pf_traces}/tiny.trace|3" FAIL)

# Gate B: tiny index dumps and structure lines. The dump and the structure
# line must not depend on the buffer policy or the frame count; the buffer line
# that follows is checked for format only here (exact values in GoogleTest).
set(_pf_hash_struct "hash,3,4,2,2,1,30")
set(_pf_btree_struct "btree,3,9,5,1,1,8,56")
if(TARGET index_sim)
  foreach(_p lru clock lru2 arc)
    set(_pf_buf_re "^${_p},[0-9]+,[0-9]+,[0-9]+,[0-9]+,[0-9]+,[01]\\.[0-9][0-9][0-9][0-9]$")
    foreach(_f 1 3 64)
      pageforge_cli_test(cli_hash_dump_${_p}_${_f} index_sim
        "${_pf_traces}/idx_tiny_hash.ops|hash|${_f}|${_p}|--dump"
        DUMP "${_pf_expected}/idx_tiny_hash_page_accesses.txt"
        LINES "${_pf_hash_struct}" EXTRA "${_pf_buf_re}")
      pageforge_cli_test(cli_btree_dump_${_p}_${_f} index_sim
        "${_pf_traces}/idx_tiny_btree.ops|btree|${_f}|${_p}|--dump"
        DUMP "${_pf_expected}/idx_tiny_btree_page_accesses.txt"
        LINES "${_pf_btree_struct}" EXTRA "${_pf_buf_re}")
    endforeach()
    pageforge_cli_test(cli_hash_struct_${_p} index_sim
      "${_pf_traces}/idx_tiny_hash.ops|hash|3|${_p}" LINES "${_pf_hash_struct}" EXTRA "${_pf_buf_re}")
    pageforge_cli_test(cli_btree_struct_${_p} index_sim
      "${_pf_traces}/idx_tiny_btree.ops|btree|3|${_p}" LINES "${_pf_btree_struct}" EXTRA "${_pf_buf_re}")
  endforeach()
  pageforge_cli_test(cli_index_bad_kind index_sim "${_pf_traces}/idx_tiny_hash.ops|avl|3|lru" FAIL)
  pageforge_cli_test(cli_index_bad_policy index_sim "${_pf_traces}/idx_tiny_hash.ops|hash|3|mru" FAIL)
  pageforge_cli_test(cli_index_bad_flag index_sim "${_pf_traces}/idx_tiny_hash.ops|hash|3|lru|--dumpx" FAIL)
  pageforge_cli_test(cli_index_hash_range index_sim "${_pf_traces}/idx_tiny_btree.ops|hash|3|lru" FAIL)
  pageforge_cli_test(cli_index_malformed index_sim "${CMAKE_CURRENT_SOURCE_DIR}/tests/data/malformed.ops|btree|3|lru" FAIL)
endif()
