<p align="center"><img src="src/caramelo.svg" width="128" alt="Cachorro caramelo, logo do projeto"></p>

# Caramelo Scaling 1.2

Amplia jogos em janela e gera quadros intermediários. Feito em C++ e Direct3D 11, para Windows. A ampliação usa o FSR 1 da AMD.

Projeto independente, sem ligação com o Lossless Scaling. Testado em poucos PCs: falhas são possíveis.

## Qual arquivo abrir
Os programas prontos não ficam neste repositório. Gere com `compilar.sh` (veja "Compilar").

- `Caramelo-x64.exe`: Intel ou AMD
- `Caramelo-ARM64.exe`: Snapdragon e outros ARM

Exige Windows 10 1903 ou mais novo e placa com Direct3D 11.

## Uso
1. Ponha o jogo em janela ou janela sem borda.
2. Limite o FPS do jogo (ex.: 60 em monitor de 120 Hz).
3. Abra o Caramelo Scaling e escolha as opções.
4. Com o jogo em foco, tecle Ctrl+Alt+S. A mesma tecla desliga.
   Ou clique em **Ligar / desligar**: ele usa o jogo identificado, mostrado em "Jogo".

Alt+Tab pausa; o Caramelo Scaling volta junto com o jogo. "Demonstração" testa sem jogo: Espaço alterna a geração, Esc fecha.

## Opções
- **Escala**: FSR 1, Bilinear, Pixel (múltiplos inteiros) ou Nenhuma (só gera quadros).
- **Gerar quadros**: 2x, 3x, 4x ou Adaptativa (acompanha o monitor).
- **FPS alvo**: só na Adaptativa. 0 segue o monitor; ou use de 30 a 480.
- **Qualidade**: resolução da análise de movimento. Se pesar, use Leve.

Com Escala e Gerar quadros desligados, o Caramelo Scaling usa a geração Adaptativa ao ligar.

## Limite de FPS
Limite o jogo a cerca de metade do Hz do monitor, ou a 60. Sem limite, não sobra placa para gerar quadros. O contador sugere um valor quando precisa.

Minimizar esconde o Caramelo Scaling perto do relógio. O botão direito no ícone abre o menu, com **Iniciar com o Windows**.

## Identificação automática
Reconhece jogos de Steam, Epic, Xbox, GOG, EA, Ubisoft e os marcados pelo Windows. No perfil Padrão, **Ligar sozinho nos jogos** liga em qualquer jogo reconhecido, menos quando há sinais de anti-cheat. A detecção de anti-cheat pode falhar.

## Perfis por jogo
1. Abra o jogo, depois clique em **+** e escolha-o na lista.
2. Ajuste as opções. Elas ficam salvas só para esse jogo.
3. Com **Ligar sozinho neste jogo**, o Caramelo Scaling liga cerca de 2 a 4 s depois que o jogo fica em foco.

Se você desligar com o atalho, ele não religa sozinho até o jogo ser reaberto. O botão **−** remove o perfil.

## Limites
- Atraso extra de cerca de um quadro real.
- Sem HDR e sem tela cheia exclusiva.
- Pode haver falhas em bordas de objetos rápidos.
- Usa a placa de vídeo padrão do Windows.
- Evite em jogos com anti-cheat: não foi testado.

Problemas: veja `caramelo.log`, criado ao lado do programa.

## Compilar
`./compilar.sh` (MinGW-w64). Para ARM64, veja o comentário no script.

## Créditos
Ampliação com o FidelityFX Super Resolution 1, da AMD, sob licença MIT (`terceiros/FSR_license.txt`).

## Licença
Código aberto sob a licença MIT (`LICENSE`). Os arquivos em `terceiros` seguem a licença deles.
