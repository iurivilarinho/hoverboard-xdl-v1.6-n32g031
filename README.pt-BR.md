# Placa de hoverboard XDL-V1.6 (B-Ti-003, Nations N32G031): pinos, gravação e firmware aberto

*Read in English: [README.md](README.md).*

Tudo o que aprendemos para transformar um hoverboard barato, daqueles com
**uma plaquinha por roda**, em tração por controle remoto: qual é o chip da
placa, como entrar nele, o mapa completo dos pinos, um firmware de motor escrito
do zero e como comandar a placa por um Arduino com dois fios e nenhuma peça a
mais.

Se a sua placa tem **XDL-V1.6** e **B-Ti-003** escritos no verso, é esta. Não
achamos documentação nem firmware aberto para ela em lugar nenhum, então
escrevemos.

| Frente (peças) | Verso (solda) |
|---|---|
| ![Frente da placa](docs/img/placa-frente-recorte.jpg) | ![Verso da placa](docs/img/placa-verso-recorte.jpg) |

## O que funciona e o que não

Testado em uma placa (a mestre), com a roda no ar, numa bateria de hoverboard:

| Item | Situação |
|---|---|
| Chip identificado pelo gravador | Feito: Nations N32G031, com trava de leitura |
| Trava removida e firmware próprio gravado | Feito (o firmware original é apagado no processo) |
| Sensores Hall, ordem das fases, dois sentidos | Feito |
| Acionamento senoidal, inversão suave passando pelo zero | Feito |
| Limitador de corrente e corte por sobrecorrente, sem shunt | Feito; a escala em ampères é estimativa |
| Roda livre | 43 % de força deu 10 km/h por 10 s, transistores frios |
| Comandos de um Arduino Mega por um fio | Feito: 109 comandos certos, 0 errados, em 5 s |
| Leitura da tensão da bateria | Só o valor bruto; a escala em volts é suposta, não medida |
| Desligar pelo botão | Não feito; a placa desliga tirando a bateria |
| A segunda placa do par (auxiliar) | Não aberta, não gravada, não testada |
| Carga de verdade (no chão, com peso) | Não testado |

Leia os [avisos](#avisos) antes de copiar qualquer coisa.

## É a sua placa?

- Escrito no verso: `XDL-V1.6` e `B-Ti-003`.
- Uma placa por motor. O hoverboard tem duas: mestre `主板` e auxiliar `副板`,
  ligadas por um cabo de 4 fios.
- Seis transistores TO-252 marcados `PAS70N068` (70 V, 80 A, 6,8 mΩ típico).
- Um microcontrolador de 48 pinos **com a marcação raspada**.
- Sem LEDs na placa. Sem resistor shunt.
- Pinos altos de solda para bateria e motor, com nomes em chinês.

O que está escrito no verso e o que é:

| Escrito | O que é | Pinos |
|---|---|---|
| `通信` | ligação entre as duas placas (serial) | 4 |
| `霍尔` | sensores Hall do motor | 5 |
| `PKEY` / `开机` | botão de ligar | 2 |
| `充电` / `CHG` | carregador | 2 |
| `黄线 YELLOW`, `蓝线 BLUE`, `绿线 GREEN` | fases do motor | pinos altos |
| `GND SWD SCK 3V3` | furos de gravação | 4 |
| `叶子灯`, `跑马灯`, `4/6灯`, `射灯` | luzes, não usadas aqui | |
| `蓝牙` | módulo Bluetooth, não usado aqui | |

A placa documentada mais parecida é o layout **2.3.2** (FEM-V1.2-A,
GD32E230C8T6) do
[RoboDurden/Hoverboard-Firmware-Hack-Gen2.x](https://github.com/RoboDurden/Hoverboard-Firmware-Hack-Gen2.x).
A XDL-V1.6 tem quase o mesmo mapa de pinos, mas **outro chip**, então aqueles
binários não rodam nela.

## O chip: Nations N32G031

A marcação foi raspada, então o chip foi identificado pelo ST-Link:

- Responde como Cortex-M0.
- Os endereços de identificação de STM32, GD32 e MM32 não batem.
- O mapa de periféricos bate: os blocos que só o N32G031 tem respondem nos
  endereços certos (divisor em `0x40028000`, raiz quadrada em `0x40020400`), e
  os registradores de flash, RCC, GPIO e TIM1 seguem o manual do N32G031.
- Os bytes de opção em `0x1FFFF600` leem `0x00FFFF00` e a flash não pode ser
  lida: a trava de leitura está ligada.

As leituras brutas estão em [`docs/referencias/`](docs/referencias/).

Consequências:

- **O OpenOCD não tem driver de gravação para este chip.**
  [`tools/n32g031.tcl`](tools/n32g031.tcl) comanda o controlador de flash
  registrador por registrador (chaves de destrave, apagar tudo, gravar palavra
  de 32 bits, conferir). Ele carrega o `stm32f1x.cfg` só para ter um alvo
  Cortex-M; mais nada desse arquivo é usado.
- **Não dá para copiar o firmware original.** Tirar a trava apaga o chip
  inteiro. Não há como voltar ao funcionamento de hoverboard.
- A biblioteca do fabricante (SDK Nations v1.2.0, do
  [NSING-Community/N32G031-SDK](https://github.com/NSING-Community/N32G031-SDK))
  está em `firmware/source/vendor/`, sem alteração.

## Mapa de pinos

Lido da configuração de portas do firmware original antes de apagar, e depois
confirmado pino a pino com o nosso firmware.

| Função | Pino | Observação |
|---|---|---|
| Lado alto amarelo / azul / verde | PA8 / PA9 / PA10 | TIM1 CH1-3, **AF2**, ativo em nível alto |
| Lado baixo amarelo / azul / verde | PB13 / PB14 / PB15 | TIM1 CH1N-3N, **AF1**, **ativo em nível baixo** |
| Hall A / B / C | PC14 / PB11 / PA1 | bit 0 / bit 1 / bit 2 |
| Trava de energia | PB2 | em alto mantém a placa ligada |
| Buzzer | PF0 | |
| Serial TX / RX | PA2 / PA3 | USART1, AF1, no conector `通信` |
| Tensão da bateria | PA4 (ADC canal 4) | 1584 contagens numa bateria de 36 V meio descarregada; escala não calibrada |
| Leitura das fases azul / verde | PB0 / PB1 (ADC canais 8 / 9) | usadas como leitura de corrente |
| SWD | PA13 / PA14 | furos de gravação |
| PA6, PA7 (ADC canais 6 / 7) | | não acompanham a corrente do motor nesta placa |

Sequência dos Hall girando "para frente" (roda vista de frente girando para a
esquerda): `1 → 3 → 2 → 6 → 4 → 5`.

Tabela de 6 passos que casa com ela (para frente):

| Hall | 1 | 3 | 2 | 6 | 4 | 5 |
|---|---|---|---|---|---|---|
| Aciona | C+ A− | C+ B− | A+ B− | A+ C− | B+ C− | B+ A− |

A = amarelo, B = azul, C = verde.

## O que nos custou horas

1. **PB13 a PB15 precisam de AF1, não AF2.** Com AF2 os pinos ficam em nível
   baixo, e baixo é *ligado* no lado de baixo: os três transistores de baixo
   conduzem juntos.
2. **O lado de baixo liga em nível baixo.** Desligado é: pinos do lado alto em
   baixo e pinos do lado baixo em alto. O `startup.c` força esse estado antes de
   qualquer outra coisa, e de novo no tratador de falha.
3. **Não existe shunt.** A corrente é lida pela queda de tensão no transistor de
   baixo da perna que está presa ao terra (azul por PB0, verde por PB1; a
   amarela não tem leitura). O valor de repouso é medido ao ligar. Cerca de
   4,3 contagens por ampère é estimativa pela folha de dados do transistor, não
   medição.
4. **O gravador pega ruído quando o motor puxa corrente.** O OpenOCD pode
   mostrar "clearing lockup after double fault" e perder a ligação com a placa
   funcionando normal. Não leia durante teste de corrente alta (`poll off`);
   leia depois os resultados guardados. Por isso o firmware mantém o estado num
   bloco no início da RAM.
5. **A primeira tentativa de gravar costuma falhar ao conectar.** Repetindo,
   funciona.
6. **Não há documento dizendo que o pino da serial aguenta 5 V.** Por isso o
   lado do Arduino nunca coloca nível alto no fio (veja abaixo).
7. **19200 não funciona com esse truque.** O fio só sobe pelo resistor interno
   do chip, e uns quatro em cada cinco comandos chegavam estragados. A 4800 o
   erro é zero.

## Gravação

Precisa de um ST-Link (clone serve), OpenOCD 0.12 e o compilador Arm GNU. Os
scripts são PowerShell e esperam os dois na mesma pasta; aponte
`XDL_TOOLS_ROOT` para ela (veja [`tools/comum.ps1`](tools/comum.ps1)).

ST-Link nos quatro furos do meio da placa (os nomes estão no verso):

| Placa | ST-Link | |
|---|---|---|
| `GND` | GND | sempre |
| `SWD` | SWDIO | sempre |
| `SCK` | SWCLK | sempre |
| `3V3` | 3.3V | só com a bateria desligada |

```powershell
# só leitura: qual é o chip e se está travado
tools\identificar.ps1

# tira a trava de leitura. APAGA O FIRMWARE ORIGINAL PARA SEMPRE.
openocd -f tools/n32g031.tcl -c "n32_unprotect" -c shutdown

# compila e grava o firmware de tração
tools\compilar.ps1 cortador
tools\gravar.ps1 cortador
```

O `gravar.ps1` apaga, grava, confere e inicia o firmware. Há uma imagem pronta
em [`firmware/bin/cortador.bin`](firmware/bin/).

## Firmware

C puro sobre a biblioteca do fabricante, sem sistema operacional. Fonte em
[`firmware/source/src/`](firmware/source/src/). Cada `main_*.c` é uma imagem,
compilada com `compilar.ps1 <nome>`; são os passos que demos, em ordem:

| Imagem | O que faz |
|---|---|
| `teste` | Ponte desligada. Mostra Hall, ADC e botão. Primeira gravação segura. |
| `mapa` | Ponte desligada. Registra a sequência dos Hall enquanto você gira a roda na mão. |
| `motor` | Seis passos, comandado pelo gravador, com limite rígido de força e de tempo. |
| `cortador` | O de verdade: senoidal, limitador de corrente, comando pela serial. |

O `cortador` em resumo:

- PWM de 16 kHz, tempo morto de 60 contagens, tabela de cosseno de 384 passos.
- Ângulo do rotor interpolado entre as bordas dos Hall; volta para o centro do
  setor quando a roda está lenta ou girando contra o comando.
- Rampa no comando, então a inversão passa suave pelo zero (uns 1,5 s de +20 %
  a −20 %).
- Limite suave de corrente, que recua a força, e corte rígido, que para. A
  falha limpa quando o comando volta a zero.
- Força limitada a 60 %. Para se ficar 300 ms sem comando válido.
- Bloco de estado em `0x20000000`, legível pelo gravador a qualquer momento (a
  struct `Status` no topo do `main_cortador.c` lista os campos).

## Comando pela serial

O mesmo quadro do "RemoteUart" do firmware Gen2.x, então um único programa de
Arduino comanda os dois tipos de placa:

```c
struct Command {            // little endian, sem preenchimento, 9 bytes
    uint8_t  start;         // '/'
    int16_t  speed;         // -1000 .. 1000
    int16_t  steer;         // -1000 .. 1000
    uint8_t  stateMaster;
    uint8_t  stateSlave;
    uint16_t crc;           // CRC-16, polinômio 0x1021, valor inicial 0
};
```

**4800 baud**, 8N1, 3,3 V. Cada placa calcula a própria roda: `speed + steer`
na esquerda, `speed - steer` na direita (`WHEEL_LEFT` no `main_cortador.c`).
Depois do reset o firmware escuta os dois pinos de serial do conector e fica
com o que tiver tráfego, então o fio pode ir em qualquer um dos dois.

## Ligação com o Arduino Mega: dois fios, sem resistor

Solde no **verso** da placa mestre, nas ilhas do conector `通信`. A ilha
quadrada é o pino 1.

| Ilha do `通信` | O que é | Liga em |
|---|---|---|
| 1 (quadrada) | 12 a 15 V | nada. Queima o pino do Arduino. |
| 2 | serial (PA3) | Mega pino 14 |
| 3 | serial (PA2, por eliminação) | nada |
| 4 | GND | Mega GND |

O cabo entre as duas placas continua encaixado no mesmo conector pela frente,
sem mexer.

O Mega trabalha em 5 V e a placa em 3,3 V. Em vez de conversor de nível, o
programa em [`arduino/cortador_4x4/`](arduino/cortador_4x4/) gera o quadro no
pino 14 em **dreno aberto**, por interrupção de timer: o pino só puxa o fio
para o terra ou solta, e o resistor interno do N32G031 leva o fio de volta a
3,3 V. Use o pino 14 só com esse programa, e grave o Mega **antes** de soldar
o fio.

O guia completo, com as ilhas marcadas nas fotos reais, está em
[`docs/ligacao.html`](docs/ligacao.html) (abra no navegador), ou leia online em
<https://iurivilarinho.github.io/hoverboard-xdl-v1.6-n32g031/ligacao.html>.

A ilha 1 ter 12 a 15 V vem da foto anotada da placa parente, não de medição na
nossa. As ilhas 2 e 4 estão confirmadas pela comunicação funcionando.

## Medido na bancada

- Roda travada pelo próprio motor: o limitador segurou a força em cerca de
  14,5 % para pedidos de 15, 20 e 25 %, sem falha.
- Roda livre: 30 % → 6,9 km/h; 43 % → 10,0 km/h, estável por 10 s.
- Inversão de +20 % para −20 %: suave, uns 1,5 s, sem corte.

A velocidade supõe 90 passos de Hall e 0,52 m por volta da roda. Os registros
estão em [`docs/referencias/`](docs/referencias/).

## Avisos

- **Tirar a trava apaga o firmware original e não tem volta.**
- Um estado errado da ponte põe a bateria em curto pelos transistores. Teste
  código novo com a roda no ar, força baixa e um jeito de cortar a bateria.
- Bateria de hoverboard é lítio de 36 V com corrente de curto alta. Ponha
  fusível no positivo.
- Nunca ligue o fio de 3,3 V do ST-Link com a bateria conectada.
- É trabalho de hobby testado em uma única placa. Sem garantia nenhuma.

## Organização

```
arduino/cortador_4x4/   programa do Mega: iBUS do FlySky, par de trás na Serial2, par da frente no pino 14
docs/ligacao.html       guia de ligação sobre as fotos reais
docs/referencias/       leituras brutas: identificação, portas do firmware original, testes de bancada
firmware/source/src/    nosso firmware
firmware/source/vendor/ SDK Nations N32G031 v1.2.0, sem alteração
firmware/bin/           imagens prontas
tools/                  compilar, gravar e rotinas do OpenOCD
```

## Créditos e licença

- Protocolo, mapa de pinos da placa parente e a ideia de que dava para fazer:
  [RoboDurden/Hoverboard-Firmware-Hack-Gen2.x](https://github.com/RoboDurden/Hoverboard-Firmware-Hack-Gen2.x).
- `firmware/source/vendor/` é copyright Nations Technologies Inc. e mantém a
  própria licença (veja o cabeçalho dos arquivos).
- Todo o resto é distribuído sob a GNU General Public License v3.0, veja
  [LICENSE](LICENSE).

Achou um erro, ou fez a placa auxiliar funcionar? Abra uma issue.
