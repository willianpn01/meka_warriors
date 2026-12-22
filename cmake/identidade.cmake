# Identidade de rede: só o que decide se duas cópias simulam igual. Não entram sistema, compilador nem caminhos,
# para Linux e Windows se entenderem (o engine mistura tudo isso em snesrecomp_netplay_build_digest).
# Uso: cmake -DRAIZ=<port> -DMOTOR=<snesrecomp> -DUI=<recomp-ui> -DPROTOCOLO=<n> -DCAMINHO=<SNESRECOMP_ENGINE_PATH>
#            -DSAIDA=<mw_identidade.h> [-DGEN=<src/gen>] -P identidade.cmake
if(NOT GEN)
    set(GEN "${RAIZ}/src/gen")
endif()

# Lista por exclusão: um fonte novo entra sozinho. De fora, só o que é menu, aviso e sala.
file(GLOB fontes RELATIVE "${RAIZ}/src" "${RAIZ}/src/*.c" "${RAIZ}/src/*.h" "${RAIZ}/src/*.cpp" "${RAIZ}/src/*.inc")
list(FILTER fontes EXCLUDE REGEX "^mw_(menu|avisos|sala)")
list(SORT fontes)
file(GLOB_RECURSE gerados RELATIVE "${GEN}" "${GEN}/*")
list(SORT gerados)
if(NOT gerados)
    message(FATAL_ERROR "identidade de rede: ${GEN} está vazio")
endif()

file(READ "${RAIZ}/VERSION" versao)
string(STRIP "${versao}" versao)
set(tudo "versao=${versao}\nprotocolo=${PROTOCOLO}\ncaminho=${CAMINHO}\n")
macro(soma base nome)
    file(READ "${base}/${nome}" texto)
    string(REPLACE "\r" "" texto "${texto}")  # checkout com CRLF conta igual
    string(SHA256 h "${texto}")
    string(APPEND tudo "${nome}=${h}\n")
endmacro()
foreach(f IN LISTS fontes)
    soma("${RAIZ}/src" "${f}")
endforeach()
string(APPEND tudo "gen:\n")
foreach(f IN LISTS gerados)
    soma("${GEN}" "${f}")
endforeach()

# Revisão fixada do engine e do menu. Árvore suja ou sem git: entra um número sorteado, guardado na pasta de build,
# e a cópia só se entende com ela mesma. Nada casa por engano.
find_package(Git QUIET)
set(suja "")
foreach(dir "${MOTOR}" "${UI}")
    set(rev "")
    set(estado "?")
    set(ok 1)
    set(topo "")
    if(GIT_FOUND)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse --show-toplevel
            OUTPUT_VARIABLE topo OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE ok)
    endif()
    file(REAL_PATH "${dir}" real)
    if(ok EQUAL 0 AND topo STREQUAL real)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" rev-parse HEAD
            OUTPUT_VARIABLE rev OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" status --porcelain
            OUTPUT_VARIABLE estado OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE ok)
    endif()
    if(rev STREQUAL "" OR NOT estado STREQUAL "")
        set(suja "${suja} ${dir}")
    endif()
    string(APPEND tudo "rev=${rev}\n")
endforeach()
if(suja)
    get_filename_component(pasta "${SAIDA}" DIRECTORY)
    if(NOT EXISTS "${pasta}/mw_identidade.sorteio")
        string(RANDOM LENGTH 32 sorteio)
        file(WRITE "${pasta}/mw_identidade.sorteio" "${sorteio}")
    endif()
    file(READ "${pasta}/mw_identidade.sorteio" sorteio)
    string(APPEND tudo "suja=${sorteio}\n")
    message(WARNING "identidade de rede: árvore modificada ou sem git em${suja}. "
        "Esta cópia só joga on-line com outra feita desta mesma pasta de build.")
endif()

string(SHA256 id "${tudo}")
file(WRITE "${SAIDA}.tmp" "#define MW_IDENTIDADE \"${id}\"\n")
file(COPY_FILE "${SAIDA}.tmp" "${SAIDA}" ONLY_IF_DIFFERENT)
message(STATUS "identidade de rede: ${id}")
