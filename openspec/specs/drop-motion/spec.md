# drop-motion Specification

## Purpose

Контракт перехода одного экземпляра «Капли» между свёрнутым и раскрытым состояниями. Отделяет время перехода от отрисовки и системного ввода.

## Requirements

### Requirement: Остановка в покое

Модель SHALL запрашивать обновления перехода только во время движения. Последнее изменение положения требует показа, даже если следующий кадр уже не нужен.

#### Scenario: Новая капля

- **WHEN** создаётся экземпляр без команды раскрытия
- **THEN** его прогресс равен нулю и кадр перехода не нужен

#### Scenario: Завершённый переход

- **WHEN** прошедшего времени достаточно для достижения цели
- **THEN** модель сообщает об изменённом положении, точно достигает цели и прекращает запрашивать следующие кадры

#### Scenario: Повтор команды в покое

- **WHEN** капля уже раскрыта и повторно получает ту же цель
- **THEN** повторное обновление времени не требует перерисовки

### Requirement: Обратимое движение

Модель SHALL сохранять текущую долю перехода при смене направления и принимать прошедшее время от вызывающей стороны.

#### Scenario: Курсор возвращается на полпути

- **WHEN** во время раскрытия запрошено сворачивание и до его завершения повторно запрошено раскрытие
- **THEN** каждая смена цели сохраняет текущую позицию, а следующий положительный шаг меняет её в выбранную сторону

#### Scenario: Разная частота обновлений

- **WHEN** полное время раскрытия передано целиком или разбито на короткие интервалы
- **THEN** оба экземпляра останавливаются на полностью раскрытом состоянии без дополнительного шага

#### Scenario: Пустой шаг

- **WHEN** разница во времени нулевая или отрицательная
- **THEN** прогресс остаётся неизменным

### Requirement: Независимость экземпляров

Изменение одного экземпляра SHALL сохранять состояние и потребность в обновлении каждого другого экземпляра.

#### Scenario: Активна одна капля

- **WHEN** первая капля раскрывается рядом со второй неподвижной
- **THEN** вторая сохраняет своё положение и не запрашивает кадр

### Requirement: Refresh-paced active motion
The Windows runtime and Studio hover preview SHALL target the current window monitor's configured refresh rate while a transition is active. Motion SHALL use monotonic elapsed time and retain the existing duration and reversal behavior.

#### Scenario: High-refresh monitor
- **WHEN** a transition runs on a monitor configured for 165 Hz
- **THEN** frame deadlines are separated by 1/165 second, subject to rendering and scheduling capacity

#### Scenario: Fractional or changed refresh
- **WHEN** the display uses a fractional refresh rate or the active window changes monitor
- **THEN** subsequent deadlines use the current rate without accumulated integer-millisecond drift

#### Scenario: Delayed rendering
- **WHEN** rendering misses one or more deadlines
- **THEN** the scheduler skips missed deadlines and advances motion from elapsed time without queuing catch-up frames

#### Scenario: Idle and independent windows
- **WHEN** a transition reaches its final frame
- **THEN** the window cancels frame wake-ups and leaves other windows' scheduling unchanged

#### Scenario: Unavailable display information or timer
- **WHEN** current display information or high-resolution timing is unavailable
- **THEN** the scheduler falls back to a safe refresh estimate or compatible timer without preventing completion and cancellation

### Requirement: Начальная длительность раскрытия

Для новых пространств всех стилей Студия и Runtime SHALL использовать длительность раскрытия 450 мс по умолчанию.

#### Scenario: Сохранённые настройки

- **WHEN** пользователь открывает ранее созданное пространство с сохранённой длительностью
- **THEN** используется сохранённое значение
- **AND** новые обычные и временные пространства получают 450 мс

## Verification

[Тесты модели](../../../tests/drop_motion_tests.cpp) выполняются командой `ctest --preset release -R drop.motion`.
