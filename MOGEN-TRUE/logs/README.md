# Логи проверки GPU на живом устройстве

Сняты 2026-12-09 на Pixel 6 Pro (raven, Tensor GS101, Mali-G78).

Переменные окружения при запуске:
```
LD_LIBRARY_PATH=/root/gl
MOGEN_KBASE_NODE=0
MESA_LOADER_DRIVER_OVERRIDE=panfrost
```

## Что доказывает каждый лог

### eglfinal.log — ГЛАВНЫЙ АРТЕФАКТ
Доказывает, что GL-контекст создаётся и драйвер опознаёт GPU:

```
MOGEN: gallium attached to kbase node /dev/mali0 (gpu_id=0x92020010)
GL_RENDERER = Mali-G68 MC20 (Panfrost)
GL_VENDOR   = Mesa
GL_VERSION  = OpenGL ES 3.1 Mesa 26.3.0-devel
GLSL        = OpenGL ES GLSL ES 3.10
```

Оговорка про строку «Mali-G68»: в `src/panfrost/model/pan_model.c` обе записи
Mali-G78 (prod_id `9,2,4` и добавленная `9,2,2`) помечены первым ярлыком
`"G68"`. Формат строки — `"%s MC%u (Panfrost)"`. Поэтому «G68» это ярлык
модели в таблице Mesa, а не ошибка опознания. Реальный GPU — Mali-G78 MP20,
`gpu_id = 0x92020010`.

md5: 13eaac1a3cdefe2bfe2ec9b57271c1d7

### eglq4-context.log
Доказывает отдельно создание и активацию контекста:
`eglChooseConfig` находит конфиг, `eglCreateContext` возвращает валидный
указатель, `eglMakeCurrent` = 1.

md5: 60678ef0dd30c29c99c381b0b5039183

### gl_smoke.log — ОТРИСОВКА НЕ ПРОШЛА
Доказывает, где именно остановилось. `JOB_SUBMIT` проходит (атом принимается
ядром), но событие завершения не приходит за 5 с, затем падение:

```
MOGEN kbase-jm: no completion event for atom 1 after 5000 ms
panfrost_batch_submit failed: 25
export failed
Segmentation fault
```

Это и есть текущая граница: контекст есть, кадра нет.

md5: d57ff07be1ebaf404cda061836652f61
