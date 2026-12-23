# Three layers: the VM ships in games, the compiler and the type checker only in the tools.
if(SPFX_DEP_IMPORT)
  # Only C++ needs to be told that the functions have C names; in C the headers' own `extern` is right.
  set(luau_defines LUA_USE_LONGJMP=1
    "$<$<COMPILE_LANGUAGE:CXX>:LUA_API=extern \"C\">" "$<$<COMPILE_LANGUAGE:CXX>:LUACODE_API=extern \"C\">")
  spfx_import(luau CXX LIBS Luau.VM Luau.Common INCLUDES include/VM include/Common DEFINES ${luau_defines})
  spfx_import(luau_tools CXX
    LIBS Luau.Analysis Luau.Config Luau.Compiler Luau.Bytecode Luau.Ast
    INCLUDES include/Analysis include/Config include/Compiler include/Bytecode include/Ast
    LINK dep::luau)
  return()
endif()

set(LUAU_BUILD_CLI OFF)
set(LUAU_BUILD_TESTS OFF)
set(LUAU_EXTERN_C ON)
foreach(option LUAU_BUILD_CLI LUAU_BUILD_TESTS LUAU_EXTERN_C)
  set(${option} ${${option}} CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${SPFX_DEP_SOURCE}" luau EXCLUDE_FROM_ALL)
foreach(part Common Ast Bytecode Compiler Config Analysis VM)
  add_custom_target(want_${part} ALL DEPENDS Luau.${part})
  install(TARGETS Luau.${part} ARCHIVE DESTINATION lib)
  install(DIRECTORY "${SPFX_DEP_SOURCE}/${part}/include/" DESTINATION include/${part})
endforeach()
