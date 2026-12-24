# 문제 해결

## 실행 파일 바이트가 다를 때

대상 파일을 그대로 보존하세요. 컴파일러 소스가 해당 릴리스와 일치하는지, 로컬 수정이 있는지 확인합니다. 변환기 기준은 Jihoop 0.14.1의 `fa4c61d`입니다. 불일치는 검증 실패로 처리하세요.

## 릴리스 파일을 찾지 못할 때

두 번째 인수로 `jihoop-x86_64-linux.gz`, `jihoop-aarch64-linux.gz`, `jihoop.wasm`이 들어 있는 디렉터리를 전달하세요. 리눅스 바이너리는 압축을 풀고 비교합니다.

[번들 시드 비교하기](start.md) · [참고 문서](https://github.com/jihoop-lang/jihoop-boot/blob/main/README.ko.md)
