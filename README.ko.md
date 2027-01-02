# jihoop-boot

[사용 설명서](https://jihoop-lang.github.io/jihoop-boot/ko/) · [English](README.md)

시스템 C 컴파일러로 현재 Jihoop 컴파일러 소스를 빌드합니다.
[변환기](docs/ko/translator.md)는 [Jihoop main](https://github.com/jihoop-lang/jihoop/tree/main)의
컴파일러와 정규식 라이브러리, 대화형 프롬프트, Jihoox 이미지 배치에 쓰이는 문법을 지원합니다.
Jihoo, Jihoop 실행 파일, 미리 생성한 파서, Git 이력 없이 동작합니다.

## 시드 비교하기

x86-64 리눅스에서 C11을 지원하는 GCC 또는 Clang, libc 헤더, POSIX 셸과
일반적인 리눅스 유틸리티를 준비하세요. 이 저장소 옆에 시드와 같은
버전의 Jihoop 소스를 두고 이 디렉터리에서 실행합니다.

```sh
./verify
CC=clang ./verify ../jihoop
```

두 번째 명령은 Clang으로 검사를 반복합니다. `CC`에는 실행 파일 하나를
지정하세요. [검증 스크립트](verify)는 컴파일러, 라이브러리, 증명 소스
디렉터리만 전용 임시 디렉터리에 복사합니다. 일치한 실행 파일의 해시를
출력하고 오류가 생기면 0이 아닌 상태로 종료합니다. 시드를 만든 뒤
컴파일러 소스가 바뀌었다면 정상적인 변경으로도 결과가 달라질 수 있습니다.

검증 스크립트는 CPU에 따라 `bootstrap/jihoop-x86_64-linux` 또는
`bootstrap/jihoop-aarch64-linux`를 직접 읽습니다. 파일이 없으면 이전
버전의 `.gz` 파일을 읽습니다. 압축된 파일을 검사할 때만 gzip이 필요합니다.

컴파일러 전용 릴리스를 검증할 때는 해당 소스와 `jihoop-x86_64-linux.gz`,
`jihoop-aarch64-linux.gz`, `jihoop.wasm`이 있는 디렉터리를 함께 지정하세요.
리눅스 파일은 압축을 풀어 gzip 메타데이터를 제외하고 실행 파일 세 개의
바이트를 비교합니다.

```sh
./verify ../jihoop /path/to/release
```

다섯 대상의 컴파일러를 한 번에 비교하려면 압축하지 않은
`jihoop-x86_64-linux`, `jihoop-aarch64-linux`, `jihoop-x86_64-windows.exe`,
`jihoop-aarch64-macos`, `jihoop.wasm`을 같은 디렉터리에 두세요.
`--all`은 다섯 파일이 모두 있는지 먼저 확인하고 각 대상을 다시 빌드해
바이트 단위로 비교합니다. x86-64 Linux에서 비교 대상 파일을 실행하지
않고 모든 대상의 검증을 마칠 수 있습니다.

```sh
./verify --all ../jihoop ../jihoop/out/candidates
```

## 시드 없이 빌드하기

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
예외 처리에 [runtime.h](src/runtime.h)를 사용합니다. 최종 컴파일러는
Jihoop 자체 코드 생성기와 시작 코드를 사용합니다.

## 검증 범위

자체 호스팅 릴리스에 [다종 이중 컴파일](https://dwheeler.com/trusting-trust/)을
적용합니다. 먼저 검토한 컴파일러 소스를 C로 변환해 호스트 도구로 빌드합니다.
그 실행 파일로 같은 Jihoop 소스를 릴리스와 같은 타깃과 옵션으로 컴파일합니다.
이 두 번째 결과를 검증 대상과 비교합니다. 검증 대상이나 이전 버전의
바이너리는 실행하지 않습니다.

일치하면 바이너리에만 전파된 변조가 없다는 근거가 됩니다. 소스가 의도한
컴파일러를 구현하고, 독립 변환기가 이 빌드에 필요한 동작을 보존하며,
호스트 도구와 비교 과정을 신뢰할 수 있다는 전제가 있습니다. 양쪽 소스를
검토하고 낯선 코드는 격리된 호스트에서 검사하세요. 임시 디렉터리에는
샌드박스 기능이 없습니다. 소스 자체의 안전성이나 호스트 무결성은 별도로
확인해야 합니다.

## 지원 범위와 테스트

[lex.c](src/lex.c)가 소스를 토큰으로 나눕니다. [main.c](src/main.c)는
로컬 모듈과 포함 파일을 읽고 선언을 모아 레코드 배치를 정합니다.
타입 매개변수가 한두 개인 선언은 구체적인 타입별로 특수화합니다.
[expr.c](src/expr.c)와 [body.c](src/body.c)는 함수 인수를 왼쪽부터 평가하는
순서를 보존하며 고정 배열, 슬라이스, 콜백과 합 타입의 패턴 매칭을 변환합니다.
호스트의 64비트 포인터, 2의 보수 정수와
부호 있는 산술 오른쪽 시프트를 사용합니다. 타입이 올바르고 진입점이
`main(argc: i64, argv: **u8) -> i64`인 컴파일러 소스를 전제로 합니다.
일반 타입 검사와 배열 범위 검사는 생략합니다. 순수한 `comptime` 호출은
실행 시 평가하며 내장 시작 코드 문자열의 어셈블리는 그대로 보존합니다.
지원하지 않는 입력은 변환에 실패하거나 잘못된 C 코드를 만들 수 있습니다.

개발용 테스트에는 [Jihoop main](https://github.com/jihoop-lang/jihoop/tree/main)을
빌드하고 `out` 디렉터리를 `PATH`에 추가하세요. 통합 테스트는 기본적으로
`../jihoop`을 사용합니다. 다른 소스를 쓰려면 `JIHOOP_SOURCE`를 지정하세요.
CI 명령은 단위 테스트와 오류 진단 테스트를 실행하고 생성한 C 코드를 검사합니다.
컴파일러의 아레나를 사용한 문자열 형식화도 확인합니다.

```sh
jihoop build --offline
jihoop ci --offline
```

시드를 비교할 때는 검증 대상과 일치하는 버전의 소스가 필요합니다.
독립 검증은 `./verify`로 직접 수행합니다. 일치하는 입력과 일부러 바꾼 입력을
사용해 검증 스크립트를 테스트하려면 다음 명령을 실행하세요.

```sh
jihoop test --offline integration/compiler integration/raw_mismatch integration/mismatch integration/wasm
```

다섯 실행 파일을 모두 `out/candidates`에 준비한 소스에서는
`jihoop test --offline integration/all_targets`도 실행할 수 있습니다.
