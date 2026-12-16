

```
./rta_wav_resample_finalizer \
  --in track_44100.wav \
  --out track_48000_finalized.wav \
  --rate 48000 \
  --preset 1 \
  --flight 0.4 \
  --ny-mix 0.35 \
  --ny-duck 0.50
```


```
add_executable(rta_wav_resample_finalizer
    examples/cli/WavResampleFinalizerCli.cpp
)
target_link_libraries(rta_wav_resample_finalizer PRIVATE rta_ops)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(rta_wav_resample_finalizer PRIVATE -Wall -Wextra -Wpedantic)
endif()
```


