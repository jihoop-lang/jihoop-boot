# 시드 없이 빌드하기

중간 C 코드와 새 컴파일러를 보관하려면 이 디렉터리에서 실행하세요.

```sh
mkdir -p out
cc -std=c11 -O2 src/*.c -o out/jihoop-boot
out/jihoop-boot ../jihoop/compiler/main.jhp > out/compiler.c
cc -std=c11 -O0 -fno-strict-aliasing -Isrc out/compiler.c -o out/stage0
(cd ../jihoop && JIHOOP_LIB="$PWD/lib" ../jihoop-boot/out/stage0 build --offline -O3 --target x86_64 compiler/main.jhp -o ../jihoop-boot/out/jihoop)
out/jihoop --version
```

변환기의 두 번째 인자로 새 출력 파일을 지정해도 됩니다. 변환 실패 시
중간 결과는 폐기하세요. 생성한 C 코드는 리눅스 시스템 호출과 나눗셈
예외 처리에 [runtime.h](../../src/runtime.h)를 사용합니다. 최종 컴파일러는
Jihoop 자체 코드 생성기와 시작 코드를 사용합니다.

## 실행하는 바이너리

C 컴파일러가 변환기와 stage0을 차례로 만듭니다. stage0이 새 네이티브 컴파일러를 빌드합니다. 위 버전 명령은 새로 만든 파일만 실행합니다. 기존 검증 대상은 실행하지 않고 [검증 스크립트](compare.md)로 비교하세요.
