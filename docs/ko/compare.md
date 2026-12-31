# 시드와 릴리스 파일 비교하기

소스 버전이 비교할 컴파일러 파일과 일치하고 [변환기가 지원하는 문법](translator.md)을 사용하는지 확인하세요.

## 도구와 입력 파일 선택

x86-64 리눅스에서 C11을 지원하는 GCC 또는 Clang, libc 헤더, POSIX 셸과
일반적인 리눅스 유틸리티를 준비하세요. 이 저장소 옆에 시드와 같은
버전의 Jihoop 소스를 두고 이 디렉터리에서 실행합니다.

```sh
./verify
CC=clang ./verify ../jihoop
```

두 번째 명령은 Clang으로 검사를 반복합니다. `CC`에는 실행 파일 하나를
지정하세요. [검증 스크립트](../../verify)는 컴파일러, 라이브러리, 증명 소스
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
