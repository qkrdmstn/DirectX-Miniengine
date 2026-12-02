상태: 진행 중 — CA-4f1·4f2·4f2b·4f3a 완료, CA-4f3b 진단 완료, CA-4f4 완료(02b5fe60), CA-7b 기본값 전환 완료(이 커밋, 옵션 없이 PASS 14·회귀 8/8)

# CA-4f/4g 독립 조각과 P=0 게시 결정

상위: [CutAnyDirection.md](CutAnyDirection.md) D2·D4, [CutAnyDirectionOwnership.md](CutAnyDirectionOwnership.md), [CutAnyDirectionNested.md](CutAnyDirectionNested.md). 조사: Sonnet 읽기 전용 메모(2026-12-01, HEAD `8334a359`). 리뷰: Codex 읽기 전용(같은 날, must 11·should 7 → 아래 결정에 반영).

## 목표

- A·B_i 밖 성분(지금은 `IndepAsA`로 A에 합침)을 D4대로 본 없는 독립 Static 조각으로 게시한다.
- P=0 pending 거절(CesiumMan 04 어깨, 06 손, 07 요청 2, 08 요청 3)을 게시로 바꾼다.

## 결정

1. **옵션 경계:** 모든 CA-4f/4g 변경은 `-ma-indep 1`(owner 유효일 때만)에서만 동작한다. `-ma-indep 0`이면 `RequestBody`·`OnCutResult`의 기존 거절(P=0, `noSeparatedP`, D2 (b))과 `IndepAsA` 합침이 그대로다.
2. **독립 범위:** 이번 절단의 패치 노드(`originalCount + 2*patch + side`)를 가진 성분만 독립 후보다. 패치 노드가 없는 성분은 mask 대상이 아니므로 source에 남는다. Xbot 잔존 shell이 이 경우라는 것은 가설이며 4f1에서 성분별 패치 노드 수로 측정한다.
3. **작은 조각 예외(D4 예외, 상위 문서에도 기록):** 패치 노드 삼각형(원본 잔여 + side 노드, cap 제외) 16개 미만인 독립 후보는 A에 합친다. 상수 하나, `MAOWN indep=` 로그에 합친 수를 남긴다.
4. **굽기 pose는 요청 시점에 고정한다:** 독립 body는 요청 snapshot의 `JointsAtCut`만으로 만든 고정 팔레트(attach 보정 없음)로 게시 프레임에 굽는다. 지연 굽기 상태는 두지 않는다. 게시 프레임에 굽기 준비(PG ready 등)가 안 되면 그 요청은 장면 불변 거절(`indep bake not ready`)로 끝낸다. 굽기 후 Attachment 없음, `WorldIndependent`. 실제 구현(CA-4f3a)은 GPU 굽기 대신 압축 geometry Data를 그대로 Static 정점으로 쓴다. Data는 요청 pose로 스키닝된 component-local 위치이므로 굽기와 같은 결과이고, 게시가 늦어지면(물리 pause) 독립 조각은 요청 시점 위치에 나타난다.
5. **충돌:** `BuildDetachedCollision`의 kdop 생성을 "선택 section·component-local 위치 → AggregateGeom" 함수로 분리해 재사용한다. 충돌 사유는 굽기 뒤에 `detached kdop`으로 설정한다(`BakePatchSkin`의 `node attached` 초기화보다 뒤). 실패 시 1 mm bounds box, 그것도 실패하면 충돌 없이 게시하고 `MASTAT collision=unavailable`을 남긴다.
6. **"관절 없는 조각"은 관절의 집(home)이 아닌 조각이다(2026-12-01 개정, CA-4f2 측정 근거):** loop로 이미 A·B_i에 귀속된 성분은 그대로 둔다. 미귀속 후보 성분마다, 이번 절단 성분 중 어떤 joint J의 지배 삼각형 면적이 가장 큰 성분(J의 home)인지 본다. 어떤 J의 home이면 관절이 있는 조각이다: J가 어느 B_i subtree에도 없으면 A, 있으면 J를 포함하는 가장 깊은 B_i에 귀속한다. 여러 owner의 home이면 지배 면적이 가장 큰 owner를 쓴다. root anchor를 가진 성분은 A다. 어떤 joint의 home도 아닌 성분만 독립 Static이다(예: 길이 방향으로 떨어진 허벅지 조각). 새 B나 break는 만들지 않는다(loop가 P를 감싸지 않으면 P는 분리되지 않는다). 근거: Xbot 03에서 독립으로 잡힌 몸통 표면(1945 tris, Spine1 지배·Spine2 자식 anchor)과 팔 표면이 관절 조각이었다. **개정 2(2026-12-02, 시각적 타당성):** 어떤 joint의 home도 아닌 후보 C가 지배 면적이 있으면, C를 가장 넓게 지배한 joint J(동점은 낮은 joint 번호)의 home 성분 H와 같은 body에 합류한다. H가 A에 귀속되면 C는 A, B_i면 C는 B_i다. H가 미귀속(패치 노드 0 등)이면 J에 위 B_i subtree 규칙을 직접 적용한다. 지배 joint가 전혀 없는 후보(지배 면적 0)만 독립 Static으로 남고 16 tris 미만 병합은 유지한다. 근거: Xbot 06(손 절단)에서 손 joint 39가 지배하는 손 표면 조각 6개(`MAOWN indepHome comp=91..96 joint=39 homeComp=97`)가 독립 Static으로 바닥에 떨어져 어색했다. 합류 후보는 `MAOWN joined=[comp:joint:homeComp:body]`로 기록한다.
7. **분기 기준은 body 수가 아니라 계획이다:** 각 body에 종류(A / B_i(break 있음) / 독립)를 두고, 단일·다중 경로 선택과 불변식은 "break 수 = B 수", "body 수 = 1 + B 수 + 독립 수"로 쓴다. 바꿀 곳: `PrepareOwnership`(dedup/body 수, nested `Breaks+1` 검사), triangle-/loop-side body 범위, snapshot·attachment·remain-length 배열, `FinishCutResult`의 `m_BodySides.size()!=2` 분기, `PrepareMultiBodies`/`PrepareMultiPublication`, `BuildNestedDetachRecords`(B에만 record). 독립 body가 있는 단일 B 요청도 다중 경로를 탄다. 그래서 SkinningAllowed=false면 거절되고, 빈 A/B body는 건너뛴다.
8. **P=0 게시는 break 없는 다중 게시 상태다:** 최종 B가 0개면 `QueueBreaks`를 생략하고 `Update`가 "no-break publish" 상태를 직접 처리한다(`ConsumeMultiBreak`의 break 대기 분기를 우회). 요청 시점 rig/topology 세대를 저장해 게시 직전 같은지 확인하고(다르면 Stale 거절), 게시 전후 constraint 수 변화 0을 검사한다. mask 1회, detach record 0개, HUD clear·`MASTAT outcome=published reason=Published breaks=0`을 기존과 같게 남긴다.
9. **P=0의 A:** attach node는 스켈레톤 루트 joint, 새 Frozen 없음 + 기존 detach 이력의 Frozen 보존(`ApplyRecutDetachHistory` 경로 그대로).
10. **사전 P=0(06)은 별도 준비 경로:** MASEL P=0이면 forced-single·`selected.NodeId`·incoming 검사 대신 owner·revision·요청 pose·A snapshot을 독립으로 준비한다. D2 (b) "AlreadyBroken → Incoming not OK"는 `-ma-indep 1`에서만 제거한다. (a) Rig D5 우선·(c) rig 조기 return은 유지하고, 그로 인한 거절은 기대 결과로 따로 적는다.
11. **독립 조각의 이후 절단:** 굽힌 독립 조각은 Static 조각이므로 재절단은 Static 경로이고 detach 이력 적용 대상이 아니다.

## 단계 (각 약 300줄; Codex 구현 → 별도 Codex 리뷰 → Release 검증 → 로컬 커밋)

| 단계 | 내용 | 검증 |
| --- | --- | --- |
| CA-4f1 | `-ma-indep` 옵션, `ComponentOwnership` 독립 body 계획(패치 노드 판정·16 임계) + CPU 테스트. 진단(`MAOWN indep=` 성분별 패치 노드·삼각형 수)만, `PrepareOwnership`는 아직 소비 안 함 | CPU, 회귀 8/8, CutAnywhere on/nested 결과 불변, Xbot shell 가설 측정 |
| CA-4f2 | body 종류 표와 결정 7의 분기·불변식 전환, 독립 body snapshot(요청 pose 고정), 게시 연결(굽기 전 단계까지, 독립 body는 숨긴 채 장면 불변 거절 `indep publish pending`) | B가 있는 사례(셀 03 등)에서 body 종류·수 로그, 장면 불변 |
| CA-4f2b | 결정 6 home 규칙 구현(완료): 순수 함수 + CPU 테스트, AnchorClassify 지배 joint 캐시 사용, `MAOWN home comps=` 진단 | CPU 3종 PASS; Xbot 01/02/03 독립 수 감소(몸통·팔 표면이 A/B로), CesiumMan 04 성분 1은 A, 회귀 8/8, owner·nested 불변 — 측정 절 참고 |
| CA-4f3a (완료) | 결정 4·5: 독립 조각 게시(압축 Data 직접 사용)·kdop·SyncBodies 자동 등록, pending 거절 해제 | Release 빌드, 회귀 8/8, owner·nested 불변, indep 게시 증가 |
| CA-4f3b (진단 구현, 검증 중) | 독립 Data와 JointsAtCut 팔레트 스키닝의 오차 진단, 2초 뒤 낙하·바닥 접촉, 다중 독립 ComponentId 확인, 충돌 실패 주입 시 `collision=unavailable` 게시 확인, Xbot 06 home 미검출 조사. 옵션 `-ma-indep-checks 1`(굽기 오차·낙하·ID, `-ma-indep 1` 필요)과 `-ma-indep-collision-fail 1`(충돌 생성 실패 주입). 로그: `MAINDEP bake body= samples= max_err_mm= result=`(PASS는 0.01 mm 이하, 표본 최대 64), `MAINDEP fall body= drop_cm= contact= componentId= state= speed_cm_s= src= [paused=1]`(물리 정지 시 contact=unknown), `MAINDEP ids unique=`(게시 시), `MAINDEP fall ids unique=`(2초 뒤), `MAOWN indepHome comp= joint= area= homeComp= homeArea=` | 위 항목 |
| CA-4f4 (구현, 검증 중) | 결정 6 개정 2: 비-home 후보를 지배 joint의 home 소속(A/B_i)에 합류, 지배 joint 없는 후보만 독립. `ComponentOwnership::ApplyHomes`·`Result::Joined`·`MAOWN joined=` 진단, CPU 테스트(합류·미귀속 home·독립 잔존) | CPU PASS; Xbot 06 hand 독립 수 감소(손 표면 조각이 home body로), 회귀 8/8, `-ma-indep 0` 불변 |
| CA-4g1 | 사후 P=0(04, 07#2, 08#3): 결정 8 | 세 칸 게시, constraint 변화 0, 실패·stale 주입 시 장면 불변 |
| CA-4g2 | 사전 P=0(06): 결정 9·10 | 06 게시, 회귀 8/8, 조건 7 diff 0 |

예상 시간(Nested 단계 실측 기준): 단계당 구현 10~15분, 리뷰 2~5분, 리뷰 반영 약 10분, Release 빌드 1.5~3분, 회귀 약 1분, CutAnywhere 2회 5~6분, variety 약 11분.

## 완료 조건

- `-ma-indep 1`(+owner·nested): CutAnywhere 거절은 Xbot 09/10(기존 MI4h1)과 CesiumMan 11(기대 거절), 그리고 결정 10 (a)(c)로 적은 기대 거절뿐. CRASH 0, D3D12 오류 0, `skin_checked`가 있는 요청의 SKINSTALE 0.
- 독립 조각: 결정 4·5와 CA-4f3 검증 항목 충족, 패치 밖 잔존 shell은 움직이지 않음. 충돌 주입 실패 시 `collision=unavailable`로 게시.
- `-ma-indep 0`: 회귀 8/8, CutAnywhere on/nested/off가 CA-4e4b(`8334a359`)와 같다.
- Static 동등성 비교(상위 CA-7a: 같은 평면·요청 pose·연속 절단, 연결 성분 정규화)에서 작은 조각 A 합침 차이를 보고한다.
- 기본값 전환(`-ma-indep`·`-ma-nested`·owner)은 CA-7b에서 한다.

## CA-4f2b 구현 근거

- `ComponentOwnership::ApplyHomes`는 전체 그래프 성분의 joint별 지배 rest 면적으로 home을 구한다. home 동점은 낮은 성분 번호, owner 합계 동점은 낮은 body 번호다. loop 소유 성분은 보존하며 미귀속 패치 후보만 root-anchor 우선 A 또는 home joint의 면적 합계가 가장 큰 기존 A/B로 재귀속한다. home 없는 후보만 기존 크기 임계로 독립 계획에 남긴다.
- `PrepareOwnership`은 AnchorClassify 캐시의 지배 joint·rest 면적을 원본 잔여와 패치 side의 원본 삼각형에서 모으고, 실제 body 계획의 dedup/nested P별 자식 root와 부모 표를 전달한다. loop 기반 Missing 판정은 home으로 되살리지 않는다. `-ma-indep 0`은 추가 입력·계산을 건너뛴다.
- `-ma-loop-diag`의 기존 Quiet 조건 아래 `MAOWN home comps=[c:owner:joints..] indep=[c..]`를 남긴다. owner는 기존 body 번호(A=0), indep는 작은 조각 합침 뒤 독립 body가 남은 성분이다.
- CPU 헤더의 C++14 `cl` 명령으로 ComponentOwnership·AnchorClassify·PostCutGraph 테스트 PASS(출력은 `%TEMP%`의 각 헤더 지정 폴더). Xbot-03형 몸통/팔, home 없는 슬리버, home/owner 동점, owner별 면적 합산, root 강제 A, loop 소유 보존, nested/dedup 집합, 옵션 off 및 잘못된 입력을 검사했다. MSBuild·GPU 실행·회귀 8/8은 수행하지 않았다.
- CA-4f2 리뷰 nit인 `ComponentOwnership.h`의 `<cstddef>`·`std::size_t`를 반영했다.

## CA-4f2 구현 근거

- `PrepareOwnership`은 B가 남은 계획의 독립 성분을 A/B 뒤로 배정하고 triangle-side·loop-side 표에 반영한다. 부분 제거의 Missing 재시도와 P=0 거절은 유지한다.
- `PrepareIndependentState`는 요청 `JointsAtCut`을 복사하고 모든 joint를 Frozen, `AnimFollow=false`, 부착 노드 없음, 빈 remain-length로 준비한다. `FinishCutResult`는 압축 성공 뒤 숨긴 owner에 독립 조각 ID를 발급한다.
- `BuildBodyKinds`·`ValidateBodyPlan`은 A/B/독립 순서와 결정 7의 불변식을 계산한다. 독립 body가 있는 요청만 종류 표로 분기하며 독립 0개와 `-ma-indep 0`은 기존 경로를 쓴다. detach record는 B만 대상이다.
- `FinishCutResult`는 `MAINDEP bodies=<n> kinds=[...] tris=[b:count..]` 뒤 `RejectCutResult`의 `indep publish pending`으로 정리한다. mask·break 제출과 실제 게시는 하지 않는다. 굽기·물리 등록은 CA-4f3이다.
- CPU: 각 테스트 헤더의 C++14 명령으로 `ComponentOwnershipTests`(종류 표·불변식 12검사 추가), `AnchorClassifyTests`, `PostCutGraphTests` PASS. 출력은 각각 `%TEMP%/CA4c2CPU/`, `%TEMP%/CA4bCPU/`, `%TEMP%/CA4aCPU/`이며 빌드·실행 실측은 약 7.6초·4.9초·4.8초다. MSBuild와 GPU·셀 03 실행 검증은 미수행이다.
- diff 검토: 독립 후보 0개이면 상태 확장·종류 표 생성·추가 게시 경로를 건너뛰고 기존 nested break 불변식을 쓴다. `RequestBody`의 P=0 및 기존 거절, `ComponentOwnership::Build`의 `IndepAsA` 표 생성은 변경하지 않았다. 실행 로그의 byte 동일성은 미측정이다.

## CA-4f1 측정

`-ma-indep 1`(+owner·nested) CutAnywhere 21칸 로그의 `MAOWN indep=` 25줄(연속 절단 포함) 측정이다. 결과는 nested와 동일하다(진단만).

- 독립 후보 합계 64개: Xbot 12줄 55개(줄당 2~8), CesiumMan 13줄 9개(04 1, 07 3, 08 3, 09 1, 10 1, 나머지 칸 0). 작은 조각 합침(merged)은 CesiumMan 07·08에서 각 1개, 합계 2개.
- `shellNoPatch`(패치 노드가 없는 미소유 성분): Xbot은 86~92개로 모든 줄에서 크고, CesiumMan은 0~7개다. 독립 후보는 패치 노드가 있는 성분만이다(예: Xbot 03은 패치 있는 성분 6개 = indep 6, 나머지 약 90개는 패치 0).
- 가설 확인: Xbot의 잔존 shell은 패치 노드가 없어 mask 대상이 아니므로 독립 후보에서 빠지고 source에 남는다. 가설이 맞다.
- `-ma-indep 1`만 주고 owner를 끄면 요청마다 `MAINDEP ignored reason=comp-owner-off`가 정확히 한 줄 나온다(21요청 21줄).
- Xbot 03: indep=6, CesiumMan 03: indep=0, CesiumMan 04: indep=1(성분 1: 패치 276, 원본 2655).

## CA-4f2 측정 (2026-12-01, %TEMP%\CA4f2-Verify-20261201-220956)

- Release 빌드 61초(Opus 직접, Codex 샌드박스가 PowerShell 거부). 회귀 8/8 PASS.
- CutAnywhere owner·nested: CA-4f1과 id·class·outcome·reason·attempt·uncapped·SKINSTALE 동일(14/2/4).
- indep(+nested): PASS 5·FAIL 3·REJECTED 12·CRASH 0. 바뀐 칸은 모두 `indep publish pending` 거절이다: Xbot 01~08 전부(Xbot은 패치 성분 독립 조각이 항상 생김), CesiumMan 07/08 연속(앞 요청이 거절되어 이후 요청 장면이 달라짐), CesiumMan 10 주입2 재시도. 추가 FAIL 1은 CesiumMan 10(게시 기대). CesiumMan 03은 독립 0개라 그대로 게시. 예: `MAINDEP bodies=3 kinds=[A B Independent] tris=[0:262 1:187 2:45]`.
- 리뷰 nit(ComponentOwnership.h `<cstddef>`·`std::size_t`)는 CA-4f2b에서 반영.

## CA-4f2b 측정 (2026-12-01, %TEMP%\CA4f2b-Verify)
- Release 빌드 PASS, 회귀 8/8 PASS. owner·nested 21건 결과가 CA-4f2와 사례별로 같다(PASS 14, FAIL 2, REJ 4, 기대 거절 1).
- indep: PASS 5→7, FAIL 3→2, REJ 12→11. Xbot 01과 CesiumMan 10은 이제 게시된다.
- 독립 몸체 수: Xbot 01 7→0(게시), Xbot 02 9→3, Xbot 03 10→5. 몸통·팔 표면이 A/B로 들어갔다.
- 남은 `indep publish pending`: Xbot 02~08. CA-4f3(bake·kdop·게시)에서 해소한다.
- CesiumMan 04·06과 07/08 연속 절단의 일부 요청은 home 규칙 뒤 `P=0 pending`이 됐다. 독립 조각이 A로 귀속되면서 P=0 경로로 넘어간 것으로, CA-4g1 대상이다.
- Xbot 09/10의 `MI4h1 transformed selection mismatch` FAIL은 owner·nested에도 있는 기존 실패다.

## CA-4f3a 측정 (2026-12-01)

- Release 빌드·회귀 8/8 PASS. owner·nested는 CA-4f2b와 사례별로 같다.
- indep: PASS 7 → 14. Xbot 01~08이 모두 게시된다. `collisionUnavailable=0`, D3D12 오류 0.
- Xbot 06 hand 관찰: `MAOWN home comps=[]`(home 미검출), 독립 8개(760·264 tris 반복, Alpha_Joints 구체 조각 추정), `MAOWN comps` 표기에서 패치 노드 0으로 보이는 성분이 독립에 포함돼 결정 2 위반 여부 확인 필요, A 0 tris. CA-4f3b에서 조사한다.

## CA-4f3b 조사 (Xbot 06 hand, CA-4f3a 로그 기준)

- 결정 2 위반은 없다. `MAOWN indep=... comps=[i:a:b]`의 항목은 `성분:패치 노드 삼각형:원본 잔여 삼각형`이고, 이 목록은 독립이 아니라 A/B에 귀속되지 않은 후보 전체(`IndepAsA`)다. 패치 0인 성분(`shellNoPatch=86`)은 `ComponentOwnership::Build`와 `ApplyHomes`에서 독립 대상이 아니고 source에 남는다. 실제 독립은 `MAOWN home ... indep=[71,90~96]` 8개이며 모두 패치 노드가 있다.
- 관절 구체 조각(264·760 tris 반복)이 독립이 되는 것은 home 규칙에 따른 결과로 추정한다. home은 joint별로 지배 면적이 가장 큰 성분 하나뿐이라, 작은 구체 성분은 같은 joint를 더 넓게 지배하는 표면 성분에 밀린다. 지배 joint 캐시는 전체 section(49112 tris)을 덮으므로 캐시 누락은 아니다. `MAOWN indepHome` 진단(독립 성분의 최대 지배 joint와 그 joint의 home 성분·면적)으로 다음 실행에서 확인한다. 규칙 변경(결정 6 개정)은 확인 뒤 별도로 판단한다.
- A=0 tris는 A 성분에 패치 노드가 없어 압축된 A 조각이 비었다는 뜻이다(`MI4h1 body=0 ... empty skipped`). A 성분은 source에 그대로 남으며 이상이 아니다.
