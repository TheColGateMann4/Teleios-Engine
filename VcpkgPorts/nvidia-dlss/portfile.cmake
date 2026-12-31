set(VCPKG_POLICY_DLLS_WITHOUT_LIBS enabled) # nvngx_dlss.dll is loaded by the NGX libraries at runtime

# Teleios: single files, since the archive of the repository has 700 MB for all platforms
set(DLSS_URL "https://raw.githubusercontent.com/NVIDIA/DLSS/v${VERSION}")

function(download_dlss_file OUT_PATH FILE SHA512)
    string(REPLACE "/" "-" FILE_NAME "${FILE}")
    vcpkg_download_distfile(DOWNLOADED_FILE
        URLS "${DLSS_URL}/${FILE}"
        FILENAME "nvidia-dlss-${VERSION}-${FILE_NAME}"
        SHA512 "${SHA512}"
    )
    set("${OUT_PATH}" "${DOWNLOADED_FILE}" PARENT_SCOPE)
endfunction()

download_dlss_file(HEADER include/nvsdk_ngx.h 007f56bdddd85d8fdc1da81022137afb302bb1c0dba63b5e36f044b63f4d10858bff5f21d80e0d46d156ed34847cca92ec4830deb6ee1424091fbd1a5f4336ed)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx.h)
download_dlss_file(HEADER include/nvsdk_ngx_defs.h 605bbd1465c356516ce02903775306ba61d65a08ec4ba21823dd55486ab71bd75cc15680562946990ba1cc4a7ac1ba78a00c46e8951c9cd3b7565fb4e6f3ee3f)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_defs.h)
download_dlss_file(HEADER include/nvsdk_ngx_params.h f8b58c7e42f1948d17de5dad5c25d8341b5cf5dcb160de06de48fa2ef12ae98171e2aba8e3bd7a8e3b5321937c15f9edce7dd6aafc4dbd3588c946247322d2a4)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_params.h)
download_dlss_file(HEADER include/nvsdk_ngx_loader.h a4661533cccad7db70d589741c0e3c4a8e318c15e9dab5f88cc763f51ae8b959117b11f417d26f1b4b334a25cbeffaf2db24ed0a43b9264b50b42fe1fdcf0302)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_loader.h)
download_dlss_file(HEADER include/nvsdk_ngx_helpers.h 19f9f8c078ed310606aba35405b6b14f3ae4fa2f8c22dfecef3ff193a0498a2ce27a977a6e95287f17447886dea174a1bbfa3f9a9b766943f7bd7dd59ed0c64f)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_helpers.h)
download_dlss_file(HEADER include/nvsdk_ngx_helpers_d3d.h 274724bf280738a3b3857028c9cea137a92035f14feb2038f9620287d91ba7c0164bf08502b53d60c871c64be6842cbf45618cf925276a698c26dfc88e01c266)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_helpers_d3d.h)
download_dlss_file(HEADER include/nvsdk_ngx_helpers_cuda.h 79b5f682f89f9937ee5598b13cfe957afb459c3c1e48879376806c5fe2c0c82e8d78b6b49765cbc69ad871acf62bc2e563984f21770e21541eef07775b582119)
file(INSTALL "${HEADER}" DESTINATION "${CURRENT_PACKAGES_DIR}/include/nvidia-dlss" RENAME nvsdk_ngx_helpers_cuda.h)

download_dlss_file(RELEASE_LIB lib/Windows_x86_64/x64/nvsdk_ngx_d.lib 0809baf904b4246e2ecc35ffc4a5a88155f9c74722427a6b02d0fa85c5a4f24e9d9f759863e6fc3c7038927a14e003215f50215cda4dfbc7b4edb513e5bf58df)
file(INSTALL "${RELEASE_LIB}" DESTINATION "${CURRENT_PACKAGES_DIR}/lib" RENAME nvsdk_ngx_d.lib)

download_dlss_file(DEBUG_LIB lib/Windows_x86_64/x64/nvsdk_ngx_d_dbg.lib 781cbe38adffc42b47b31a047d73e9de7e77242a2ad0d50a787335920985b2b3160f025c509bb9a31750f6094aecb0dd80607e12ed3029ed9bc7e79b33ef4d3b)
file(INSTALL "${DEBUG_LIB}" DESTINATION "${CURRENT_PACKAGES_DIR}/debug/lib" RENAME nvsdk_ngx_d_dbg.lib)

# the release runtime in both configurations, the development one shows a watermark and may not be shipped
download_dlss_file(RUNTIME lib/Windows_x86_64/rel/nvngx_dlss.dll 0e1fbd01ef2374f68e6ff8728f8b394279e58670c02d1f2aadbc8927db97476eb7bc8dca2a3dfd17d13789e6b5ef101850dec836a7fda3e67d379d4a34dfae7d)
file(INSTALL "${RUNTIME}" DESTINATION "${CURRENT_PACKAGES_DIR}/bin" RENAME nvngx_dlss.dll)
file(INSTALL "${RUNTIME}" DESTINATION "${CURRENT_PACKAGES_DIR}/debug/bin" RENAME nvngx_dlss.dll)

download_dlss_file(LICENSE_FILE LICENSE.txt 72f5b66daad2df8b49098857adc8705dae17b60fcbefb3f8625fd252aa1e5b82dd92cb9824dd052976c73f5a0d7437ca54e593b8e9a9010758aba8887f853390)
vcpkg_install_copyright(FILE_LIST "${LICENSE_FILE}")
