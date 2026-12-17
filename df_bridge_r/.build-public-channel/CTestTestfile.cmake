# CMake generated Testfile for 
# Source directory: D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r
# Build directory: D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/.build-public-channel
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
if(CTEST_CONFIGURATION_TYPE MATCHES "^([Dd][Ee][Bb][Uu][Gg])$")
  add_test([=[dfbridge_core]=] "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/.build-public-channel/Debug/dfbridge_tests.exe")
  set_tests_properties([=[dfbridge_core]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;46;add_test;D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Rr][Ee][Ll][Ee][Aa][Ss][Ee])$")
  add_test([=[dfbridge_core]=] "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/.build-public-channel/Release/dfbridge_tests.exe")
  set_tests_properties([=[dfbridge_core]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;46;add_test;D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Mm][Ii][Nn][Ss][Ii][Zz][Ee][Rr][Ee][Ll])$")
  add_test([=[dfbridge_core]=] "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/.build-public-channel/MinSizeRel/dfbridge_tests.exe")
  set_tests_properties([=[dfbridge_core]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;46;add_test;D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;0;")
elseif(CTEST_CONFIGURATION_TYPE MATCHES "^([Rr][Ee][Ll][Ww][Ii][Tt][Hh][Dd][Ee][Bb][Ii][Nn][Ff][Oo])$")
  add_test([=[dfbridge_core]=] "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/.build-public-channel/RelWithDebInfo/dfbridge_tests.exe")
  set_tests_properties([=[dfbridge_core]=] PROPERTIES  _BACKTRACE_TRIPLES "D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;46;add_test;D:/BaiduNetdiskDownload/12/dfserver/dfserver/df_bridge_r/CMakeLists.txt;0;")
else()
  add_test([=[dfbridge_core]=] NOT_AVAILABLE)
endif()
