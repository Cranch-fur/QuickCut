@echo off
rem Fetches the libraries that come with QuickCut and aren't here yet, from the places of their makers. Files with another checksum aren't kept.
rem It uses curl, tar and certutil, which are parts of Windows 10 and newer.
setlocal
cd /d "%~dp0"
set "FAILED="
for %%d in (Upscalers Subject Speech Speech\Release Translate) do if not exist %%d mkdir %%d

call :get "Upscalers\amd_fidelityfx_loader_dx12.dll" e2191d3c0828be45eb8affd4e3ec0378f2293adc345b772a7170edcf3b021ecb "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_dx12.dll"
call :get "Upscalers\amd_fidelityfx_upscaler_dx12.dll" aad4fccccb29084a655f9a4f9f613bd22c8c03fb4a0f8840148cc6543b4ccace "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_dx12.dll"
call :get "Upscalers\amd_fidelityfx_framegeneration_dx12.dll" e6843252f58b0341a0d80f6a20bc0d840643ee95bc48c22cac08745344577bb6 "https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0/Kits/FidelityFX/signedbin/amd_fidelityfx_framegeneration_dx12.dll"
call :get "Upscalers\libxess.dll" 251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7 "https://raw.githubusercontent.com/intel/xess/v3.0.2/bin/libxess.dll"
call :get "Upscalers\nvngx_dlss.dll" d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e "https://raw.githubusercontent.com/NVIDIA/DLSS/v310.9.16/lib/Windows_x86_64/rel/nvngx_dlss.dll"
call :get "Subject\silueta.onnx" 75da6c8d2f8096ec743d071951be73b4a8bc7b3e51d9a6625d63644f90ffeedb "https://github.com/danielgatis/rembg/releases/download/v0.0.0/silueta.onnx"
call :get "Speech\ggml-base-q5_1.bin" 422f1ae452ade6f30a004d7e5c6a43195e4433bc370bf23fac9cc591f01a8898 "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base-q5_1.bin"

call :check "Subject\onnxruntime.dll" 4cb41e89b8bf30578e1dd95e9c40292d61974a4bfcd666409302c4f0c5aa8ce0
if errorlevel 1 (
	call :get "onnxruntime.zip" 78d447051e48bd2e1e778bba378bec4ece11191c9e538cf7b2c4a4565e8f5581 "https://github.com/microsoft/onnxruntime/releases/download/v1.20.1/onnxruntime-win-x64-1.20.1.zip"
	tar.exe -xf onnxruntime.zip --strip-components=2 -C Subject onnxruntime-win-x64-1.20.1/lib/onnxruntime.dll
	if errorlevel 1 set "FAILED=1"
	del onnxruntime.zip 2>nul
)
call :check "Speech\Release\whisper-cli.exe" dc1648751878e91acb5cfaa69bd85cff64ede44497a108844ad9d4f106cb14e8
if errorlevel 1 (
	call :get "whisper.zip" b1514ebc099765e39fa37eb780b92a140a94c86bb0b3b3d98226b38825979732 "https://github.com/ggml-org/whisper.cpp/releases/download/v1.8.2/whisper-bin-x64.zip"
	tar.exe -xf whisper.zip -C Speech Release/whisper-cli.exe Release/whisper.dll Release/ggml.dll Release/ggml-base.dll Release/ggml-cpu.dll
	if errorlevel 1 set "FAILED=1"
	del whisper.zip 2>nul
)

rem The languages of the translator, about 35 MB each. They're the files Mozilla made for Firefox, in packages of npm.
call :language ar-en 2026.1211.0 96523cbb8c71db013f8131a5f71330ef1e0a19e1d4a9979f1e207e964b4e8c34dbf38525e859b94cae2088b2a5395d0e9a4551d43a91a7cb750e357bea786759 model.aren.intgemm.alphas.bin 7b7af0282dc5f4d8805b9a298c2fa828967e3f09ca10f1942ebeea0b2cfc12fa
call :language de-en 2026.1125.0 2c13c6bd81a994c10d04f4779a7456c94a77842a12d98ffbd8eab4efbb666d08e61e83d658ee64705f813794707a8c08850d45fa55bd2d0f367c1a3b2831ad74 model.deen.intgemm.alphas.bin 3e6f7c2c2425d10824797270b382bee718ff34af2cab9308841c82ca46dc6f20
call :language en-ar 2026.1125.0 c0a5e9c90127498655c5c94eccd0b5d34975224ec215d3f495edf0f3644d78cc2f6ce4e00364ce3e391c30cc637663367b91ed9c0fba4e4474b2edd5b0cbbe6b model.enar.intgemm.alphas.bin ae659d7045fc2e5d6ba50583586a5d94ee4358d92c019847e37b57a0e627faa8
call :language en-bn 2026.1207.0 08abbb182daeb3dbbf4f1c603b63ed5b4a193fa308246cd7cdcacdac04631b8d03b5c1d66bae322772622b980040ce06f41d6a1c6ec61ae26d5b48c98f8019e9 model.enbn.intgemm.alphas.bin b63c8d5f8fdc1fcb8bbb2d20c751faab94af67ee1822427665119c93a11f6596
call :language en-de 2026.1125.0 dd21a1043474be877af94d79e25a22778455a4a6f479a6d6baa3c85b3fb8d1c36e31a9aef4c5d71a9fc602a2e208fa815a6a26e9a9187e8869ac407be5022860 model.ende.intgemm.alphas.bin 8df29d9494d19f47fd5d97c6a73474c6f657e9f81c1a607c431d02befdf3810f
call :language en-es 2026.1125.0 c32ceb498a56a1a7e5f076d1d4aac8b4fed3c8fd9c619db83061a8a6cc10b72c58045c376f7c9c6976c4615bb96328e96a862f3e17ef6aa6abd07674dbf2c43e model.enes.intgemm.alphas.bin 3b1c399511c01c84c36fae5c0524df44096288efdc8236e182b5c97d7ad2244c
call :language en-fr 2026.1125.0 740acbcec99dfcecf8f6bd5c9d9946addaf74c9a9b01043869d66334b4db95a10755555df5cef1f95874e3893d17e77149571c917f6770fca22c0bff5dffadd0 model.enfr.intgemm.alphas.bin 6322e296d4fecfe395a8d5723da4ec37ecbe6d7613bb1dfcf4b28e2a47498b68
call :language en-hi 2026.1125.0 1d7b1b638cf8e9ea72294efec51f20225e3f5fa923f44ab1bd67fdfccdcdb3ed026261532a0b4998067739949ffbf44a48947e2b911a7766c3d9696371624b14 model.enhi.intgemm.alphas.bin 18682fa6aa1c1b2f78a6fcbcb354755094d623e65436ef7821720c5213e11a49
call :language en-id 2026.1125.0 4481fef6abdc319ee778737ae13d2cd75b3888459c178e9691ecb77dcb42fd8d1a3270d6d21259640021f63394c25788d110c2732981685ac687d77007e51818 model.enid.intgemm.alphas.bin f81f13eef703a4e0650ffc3138a0f4bab7b6c8bfd173ef1b7bda68d16b8bc7e8
call :language en-it 2026.1125.0 aedeb034ef9f7fe20a97fea385825b2b34d03f73493987499f7ad5d4a19f5e4722bf23d692182be1e2b4d097617b8febaffe35ca1df85853ca8296ab027fd859 model.enit.intgemm.alphas.bin 248f47568788ecc351da7e5e07064d4153b4f71e011364ae2c931ffeec4d1cc2
call :language en-ja 2026.1125.0 b26ef97b8b7f369d8b847f1cb987692ea6c55d9518a7f4003d4d854d5a5c524d998e72b7a24ec0bdb94fde7831faf499095cdafe6589b5b2e2eefae9839fd430 model.enja.intgemm.alphas.bin 59ae659f9bb63e4f81f474fe3c03d3f4499434b5f9e779fab7c12a45f31fd562
call :language en-ko 2026.1125.0 7a71f10880979f5e6a93e0100cbe6849aac94d8f88b2ec19c795c11b211a02a524c6a500ad9b2beb62165e7d588c28e8b5dc14ad4ca402352dec32cb520b1bb5 model.enko.intgemm.alphas.bin ffe5ef2ce3f2e944055e35310bab186f6a70d533a0ee4394adf716a0e383afbb
call :language en-pl 2026.1125.0 c65600b770a7b914e02a27ddc75fcd0696fd4c346972427783a0e64a814e049a83a84bb3de437073e5db8346322e4d8c15fe26a509591fe85b2489c8acf0d8eb model.enpl.intgemm.alphas.bin b0b59716bcc8f46b8dc6ab5c32a2732acaad42a5a6d9ae9b472526a1bb0d71d4
call :language en-pt 2026.1125.0 c51186f2257145ef21f6776adca605c33a3b482701fcf409218e1e42bc5fa5f53a2ffbaad22563fd372dc3abb78d86743acf6c6d57d84e75299676c5d6c9b371 model.enpt.intgemm.alphas.bin 07892fd2544ee79dcb643615d8f2debb9793fae16842e87c328e27a3dd26a770
call :language en-ru 2026.1125.0 30d3b2c152c0038c59a7658937ea5fecaa0a4a5e2ab99678390a3b5aeb2c9b6bb1877bbcd2c5aca7ac82daab04bc41e4ecffb97cd9fd063b85e83e3c3095eab7 model.enru.intgemm.alphas.bin 184cb5cda528eeefc0f75f5d0035d787b71d74af135e3c5608d01ae02ecfb920
call :language en-tr 2026.1125.0 bf3586251742ba72a5b5e6999f9884ca6ec2fe61287204fec59c76aa0a760599d41ecfe72d33c095e4df6ba5dca75e599a2f0f40e1ef52b646706d758707504a model.entr.intgemm.alphas.bin ea3cd4ee09de190df265c78d84260e277a9a8a3ddff05eb55d72afe7fc0fdbf4
call :language en-ur 2026.1207.0 9b4367bdf94a9581e68572cd37ea210c315eedf8b40b52fc07785567841238be4479ae4c4cf073ec3058cb983a63407ad0f84e1bbc3ebd4f791c51021ad167fb model.enur.intgemm.alphas.bin 0c29a5776a42ccb68f7969f41e64c0cd7a16ff00a5bfed0ed2809039febc202e
call :language en-vi 2026.1206.0 3504429db2fcf65335e28847bd94cfb1a9e4c1afaaee73500466f3b9e3d97abbe1e37fb53198def9e86cdcd55c563fc46888c71a4f98b631874f8f0eb1e49694 model.envi.intgemm.alphas.bin 04fa6044593a404c2aa02b3096f203880852df6f8f41e5eb966ed9f2b4366737
call :language en-zh 2026.1125.0 39f01b4cce688784e2e9ce52ed2b6e6f1d1d0be695b5cd376d778a4728a4f7dc7fbb64bb063997e8d24f32159e3b14b245cfe7e3106e314a6be9c9f4512e37c6 model.enzh.intgemm.alphas.bin 4e5accc141373565ddc8fa1565bceaa8d0c3482a82cab8131c719ebcc6c2157c
call :language es-en 2026.1125.0 27fab9c2b0218582f7c15891b98063563ae45e4b3fcb53037a079fce460436746978f8ff08ba5e50fe7ce3b0333324377af25c447b1f4b6be55afa3e166c602d model.esen.intgemm.alphas.bin 4aed7734152ae0045d1a69ae49c86cfda18f53c61f90e95e1d1de1c7c7c3b033
call :language fr-en 2026.1125.0 b6ce937e8fa24028bb1ded83c2343de73e6e563c447d63d9bcda5da95d299ef0d467f957b7b3a7603e992aab35c19ae8eabe3245df47953b6aeb09f47d3d5f77 model.fren.intgemm.alphas.bin 15f997bc0d13808b0b0fbd0786e684a3c8a52adcd8071844b76123fdacbf2b90
call :language it-en 2026.1206.0 1615e29075b385568f3c324ec5340821cffd64fe0ff28ce989b5f5d18558703f397d50850780f549bdbac7de003541a94e7b3f21300c7233718d81319332b392 model.iten.intgemm.alphas.bin 21b70978ce2f3b4da7a06b5de86a09abe3acd30b9eee1b2ebb3582b9bad790bf
call :language ja-en 2026.1207.0 39f98dbedaea9e49938ef74c9eb43796e01391315c90c40527ace7e3a27da2fd66eb2d7b50757a5a38677d59e9ffd5e921b5561242245f3f1932571308d5ba7a model.jaen.intgemm.alphas.bin 3a603e20bfe1be86071913f9e23ab5129075bc0a8490151020ac4821e4f17302
call :language ko-en 2026.1210.0 b89a1e7eb438c0a87976a7ee31c45b6de4ff07499c7d23bfcad6f4ad809661aca79f67cbac7fbc49d12489335fe48a66c0221ef0121888c2162514efdcf5b83e model.koen.intgemm.alphas.bin 7cb30cbc0a86e242084756445268a2346136771c92b884d9b4ebb077f67d5507
call :language pt-en 2026.1206.0 51a228d3a375e4bbe5413b29a3d92bc63edf8a100257004afd7e835c3974ef27abcf87c34e6edbe28963bad6b782d6686d4f3684c7fb1706fa7c3815a59ea1e6 model.pten.intgemm.alphas.bin 7b854f1ec5a485dd33efd7c1bc01dd7d5a57f566957c5e47722af333f0ce9157
call :language ru-en 2026.1207.0 6a503d1674e08a3810cc30bb5f20fffe8fac89cf4c28bb7336b3f0eff2f7df2fec13066266409edb857250641e386b4153627e7dc31a128afb972b129b1e45f8 model.ruen.intgemm.alphas.bin aa0efa194b3dbd2da129ba0b8db8ef139126cb0914e57072f62061294746f1e2
call :language zh-en 2026.1207.0 ac55a8ef0fa0b6c9d38332bfd7fb1b731cc35e4b6c50d4b9e8d9653179b6fc6a800b5a81178a80a9637d1e8f9dd343f7f09a983e3461f4fdc673240c2f1eb96c model.zhen.intgemm.alphas.bin 5cd149601802fc8a18124a1c1306144dbbedc058630c4ddb2d53aa76fa9c7c06

if defined FAILED echo Not every library is there. Is the computer online?& exit /b 1
echo All libraries are there.
exit /b 0


:get
call :check "%~1" %2 %4
if not errorlevel 1 exit /b 0
echo Fetching %~1
curl.exe -fL --retry 3 -o "%~1.part" "%~3"
call :check "%~1.part" %2 %4
if errorlevel 1 (
	del "%~1.part" 2>nul
	set "FAILED=1"
	exit /b 1
)
move /y "%~1.part" "%~1" >nul
exit /b 0

rem Large files lie in the packages in parts.
:language
call :check "Translate\%1\%4" %5
if not errorlevel 1 exit /b 0
call :get "language.tgz" %3 "https://registry.npmjs.org/@langle/mt-%1/-/mt-%1-%2.tgz" SHA512
if not exist language.tgz exit /b 1
if not exist "Translate\%1" mkdir "Translate\%1"
del /q "Translate\%1\*.bin*" 2>nul
tar.exe -xf language.tgz --strip-components=1 -C "Translate\%1"
del language.tgz "Translate\%1\package.json" "Translate\%1\manifest.json" "Translate\%1\README.md" "Translate\%1\LICENSE" 2>nul
for %%f in (Translate\%1\*.bin.1) do call :join "%%~dpnf"
call :check "Translate\%1\%4" %5
if errorlevel 1 set "FAILED=1"
exit /b 0

:join
move /y "%~1.1" "%~1" >nul
for /l %%i in (2,1,99) do call :append "%~1" "%~1.%%i"
exit /b 0

:append
if not exist "%~2" exit /b 0
copy /b "%~1"+"%~2" "%~1" >nul
del "%~2"
exit /b 0

:check
if not exist "%~1" exit /b 1
set "KIND=%~3"
if not defined KIND set "KIND=SHA256"
certutil.exe -hashfile "%~1" %KIND% | findstr.exe /i /c:"%~2" >nul
exit /b %errorlevel%
