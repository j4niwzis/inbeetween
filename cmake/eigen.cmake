# The archive supplies headers only. Keep upstream's test suite and compiler flags
# out of the editor build and use the same headers for native and web targets.
function(cme_adapt_eigen source binary)
  add_library(Eigen3::Eigen INTERFACE IMPORTED GLOBAL)
  set_target_properties(Eigen3::Eigen PROPERTIES INTERFACE_INCLUDE_DIRECTORIES "${source}")
endfunction()

cme_declare_port(NAME eigen PROVIDES Eigen3 VERSION 3.4.0 SOURCE_ONLY ON
  URL https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz
  URL_HASH SHA256=8586084f71f9bde545ee7fa6d00288b264a2b7ac3607b974e54d13e7162c1c72)
find_package(Eigen3 3.4 REQUIRED)
