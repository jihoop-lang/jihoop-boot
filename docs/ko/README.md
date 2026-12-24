# jihoop-boot

C 도구로 Jihoop 컴파일러를 다시 빌드하고 실행 파일의 바이트를 비교하세요.

- [시드 검증](start.md)
- [예제 보기](#예제)

## 가이드

- [실행 파일 비교](compare.md) ![](@/jihoop/review.svg) 소스 버전을 맞추고 번들 시드 또는 컴파일러 릴리스 파일 세 개를 비교합니다.
- [C에서 빌드하기](build.md) ![](@/jihoop/chip.svg) 변환된 C 코드와 중간 컴파일러를 보관하고 단계별 결과를 확인합니다.
- [결과 해석](scope.md) ![](@/jihoop/board.svg) 두 번의 컴파일이 필요한 이유와 결과가 일치해도 따로 검토할 내용을 살펴봅니다.

## 예제

x86-64 리눅스의 jihoop-boot 디렉터리에서 실행하세요. 빌드 전에 양쪽 소스를 검토하세요. 검증 대상 파일은 비교할 때만 읽습니다.

### 번들 시드

```sh
./verify ../jihoop

# Clang으로 다시 확인
CC=clang ./verify ../jihoop
```

일치한 파일마다 해시가 출력됩니다. [시작하기 →](start.md)

### 릴리스 파일

```sh
./verify ../jihoop /path/to/release
```

두 번째 인자로 리눅스 실행 파일 두 개와 WebAssembly 파일이 들어 있는 디렉터리를 지정합니다. [실행 파일 비교 →](compare.md)

### 변환된 C 확인

```sh
mkdir -p out
cc -std=c11 -O2 src/*.c -o out/jihoop-boot
out/jihoop-boot ../jihoop/compiler/main.jhp > out/compiler.c
```

변환이 성공하면 `out/compiler.c`를 살펴보세요. [C에서 빌드하기 →](build.md)

## 참고 자료

- [변환기 지원 범위](translator.md) 지원 문법과 구현 파일을 살펴봅니다.
- [문제 해결](troubleshooting.md) 버전 불일치와 빠진 릴리스 파일을 확인합니다.
- [GitHub ↗](https://github.com/jihoop-lang/jihoop-boot) jihoop-boot 소스 코드와 예제, 테스트 계획을 살펴보세요.
