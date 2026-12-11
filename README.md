# aresta

Bancada de processamento de imagem em C++, escrita do zero, para estudo e
experimentação de algoritmos. Reúne o processamento clássico do livro do
Gonzalez e os algoritmos de segmentação por grafo, IFT e OIFT.

![a janela do aresta com uma cadeia montada](imagens/geral.png)

A unidade de trabalho é a **cadeia**: uma lista ordenada de operações onde a
saída de cada estágio fica guardada, inspecionável e cronometrada. Mudar um
parâmetro reavalia a cadeia inteira e mostra o efeito em qualquer ponto dela,
não só no fim.

## Exemplo

Segmentar a flor, cinco estágios:

![os estágios do pipeline, um a um](imagens/pipeline.png)

O canal `a*` do Lab separa magenta de verde num escalar só, o que deixa o
histograma bimodal e o Otsu decide sozinho. A abertura come o respingo, o
preenchimento fecha o miolo escuro, e o filtro de componentes fica com a maior.

Essa cadeia é o arquivo abaixo, e o programa lê e escreve ele:

```
aresta 1
imagem /home/ygg/Pictures/imagem.jpg
vista 6

estagio 1 canal
  de 0
  ativo 1
  espaco lab
  componente 1

estagio 2 limiar
  de 1
  ativo 1
  nivel 0.5
  otsu 1
  unidade fracao
  bits 8
```

## Núcleo

Cor é `float32` em espaço **linear**, RGBA intercalado, com stride pra recorte
sair sem cópia. A conversão de sRGB acontece só nas bordas, na leitura e na ida
pra tela. `Map<T>` é o plano escalar de mesma geometria, um valor por pixel.

Um estágio produz um de três tipos, e é isso que define o que pode ser ligado
em quê:

| tipo | representação | onde aparece |
| --- | --- | --- |
| cor | `Image`, RGBA float32 linear | imagem, composição, overlay |
| escalar | `Map<float>` | gradiente, distância, canal, espectro |
| rótulo | `Map<int32_t>` | binário, componentes, bacias, sementes |

A cadeia é tipada e recusa ligação inválida antes de rodar. Operação
polimórfica (`morfologia`, `girar`, `combinar`) declara o conjunto que aceita e
devolve o que recebeu: morfologia sobre rótulo sai rótulo, sobre escalar sai
escalar. Convolução não entra em rótulo, porque interpolar índice de região não
quer dizer nada.

As ligações são por id, não por posição, então apagar um estágio do meio não
reescreve a referência de todo mundo que vem depois. Reordenar é recusado
quando a troca faria alguém depender de quem vem depois.

## Operações

| grupo | operações |
| --- | --- |
| Tom | exposição, contraste, gama, inverter, curva por fórmula, plano de bit |
| Histograma | equalizar, CLAHE, alongar contraste, casar histograma |
| Vizinhança | convolução, médias (aritmética, geométrica, harmônica, contra-harmônica), filtro de ordem (mediana, mín, máx, ponto médio, alfa-cortada), redução adaptativa, mediana adaptativa, bilateral, non-local means, filtro guiado |
| Frequência | espectro, filtros ideal/Butterworth/gaussiano em passa-baixa, passa-alta, passa-faixa e rejeita-faixa, notch posicionado, degradação por movimento e turbulência, filtro inverso, Wiener e mínimos quadrados restritos |
| Wavelets | pirâmide gaussiana e laplaciana, DWT 2D com Haar, db2, db4 e sym4, limiar de wavelet |
| Cor | canal em RGB, HSV, HSI, Lab, YCbCr e CMY, composição, gradiente vetorial, distância a uma cor, distância à amostra (esfera, caixa, Mahalanobis), pseudo-cor |
| Binário | limiar (absoluto, fração ou nível, com Otsu), limiar local (média, gaussiana, Sauvola), multi-Otsu, Canny, zero-crossings do LoG, Hough para retas e círculos, watershed por marcadores, crescimento de região, divisão e fusão, morfologia, hit-or-miss, afinamento, preencher buracos, reconstrução geodésica, componentes conexas, transformada de distância, granulometria, superpixels SLIC |
| Geometria | redimensionar, girar, recortar, espelhar, quantizar |
| Entre estágios | combinar (soma, subtração, diferença absoluta, produto, divisão, mín, máx, média), métricas (RMSE, MAE, PSNR, SNR, SSIM), correlação com gabarito, co-ocorrência, overlay, ruído |

Ruído tem gaussiano, rayleigh, gama, exponencial, uniforme, sal e pimenta e
periódico, com semente fixa pra experimento repetir.

A morfologia em escalar aceita elemento não-plano: uma calota esférica com a
altura escolhida, que vale essa altura no centro e zero na borda da
vizinhança. Altura zero é o elemento plano de sempre. A abertura com calota
continua anti-extensiva e idempotente, e dilatar um impulso devolve a própria
calota, que é a conferência mais direta.

`granulometria` faz aberturas com o elemento crescendo de um em um e mede
quanto cada uma tira. O elemento de tamanho n é o elementar dilatado n vezes,
alternando cruz e quadrado, que dá um octógono perto do disco e custa n
passadas de 3x3. O mapa diz em que tamanho cada pixel mais caiu, e a curva
inteira sai pelo botão `copiar tabela`, em CSV. Com discos de raio 3 e 8 sobre
fundo preto, os picos caem exatamente nos tamanhos 3 e 8.

A transformada de distância aceita euclidiana exata (Felzenszwalb e
Huttenlocher, separável) ou chanfro em D4 e D8.

`métricas` compara dois estágios e sai um mapa de onde eles se afastaram, com
os números no resumo. O SSIM é a janela gaussiana 11x11 com sigma 1.5 do artigo
do Wang, e a média ignora a faixa da borda, como no código original. Em cor a
medição sai sobre o valor com gama, que é onde a literatura de PSNR e SSIM
vive; no linear o número não bate com paper nenhum. Confere com o
`scikit-image` em cinco casas.

## Convolução

![a janela do kernel](imagens/kernel.png)

`Ferramentas > Kernel` edita a matriz coeficiente a coeficiente, carrega um dos
prontos, gera por parâmetro (média, gaussiana, LoG, diferença de gaussianas,
Gabor, disco, borrado de movimento, constante) ou preenche por fórmula, onde `x` e `y` contam do
centro, `r` e `t` são as mesmas coordenadas em polar, e `a`, `b`, `c` ficam em
sliders. `gauss(r, a)` reconstrói a gaussiana, `r <= a` dá um disco.

A janela mostra a soma dos coeficientes, se a matriz é separável (a diferença
entre `w*h` e `w+h` multiplicações por pixel) e a resposta em frequência ao
vivo. Na captura acima, o LoG e o anel passa-faixa que ele é.

O botão `editar` na linha do estágio liga a janela naquele estágio, e daí em
diante mexer num coeficiente é mexer na cadeia. A janela da curva funciona
igual.

Borda em zero, estender, espelhar ou circular. O caminho é escolhido por
tamanho de kernel, e dá pra forçar:

| kernel | espacial | frequência |
| --- | --- | --- |
| 5x5 | 1.1 ms | 14.8 ms |
| 11x11 | 5.4 ms | 13.4 ms |
| 21x21 | 13.4 ms | 13.7 ms |
| 41x41 | 46.3 ms | 15.0 ms |
| 81x81 | 169.1 ms | 14.0 ms |

Medido em 736x414. O custo da FFT não cresce com o kernel, então o corte
automático fica em 25x25.

## Histograma

![a janela do histograma](imagens/histograma.png)

`Ferramentas > Histograma` mede o estágio que está na tela, não a imagem
original. Em cor mostra R, G, B e luminância, com as faixas contadas em sRGB ou
no valor linear guardado. Escala log por padrão, porque um fundo liso vira um
pico que achata todo o resto contra o eixo.

Junto vêm média, mediana, desvio, entropia e o peso da faixa mais cheia, o
nível do Otsu marcado na curva, e botões que acrescentam estágio na cadeia.

Quando a faixa mais cheia passa de metade dos pixels, a janela avisa: a
equalização global é monotônica, então tudo que entrou junto sai junto. Com 85%
dos pixels numa faixa só, como no `a*` da captura, nenhuma função de um
argumento espalha aquilo. A local escapa disso dando mapeamentos diferentes em
lugares diferentes. O estágio `equalizar` faz o mesmo aviso a partir de um
quarto.

## Sementes

O estágio `sementes` é onde o pincel escreve. A entrada só dá o tamanho, e a
saída é um mapa de rótulos que qualquer estágio de rótulo aceita: `crescer
região`, `watershed`, `distância à amostra`, e a IFT quando ela chegar.
`Ferramentas > Sementes`, ou o botão `Pintar...` no estágio, abre o pincel:
rótulo (1 é objeto, 2 é fundo, e há mais quatro), raio, apagar, e o overlay
por cima da imagem com opacidade ajustável. Com o pincel ligado, o botão
esquerdo pinta e o do meio arrasta.

As sementes são guardadas como a lista de traços, na ordem em que foram
feitos, e não como imagem pintada. Desfazer e refazer andam nessa lista, com
`Ctrl+Z` e `Ctrl+Shift+Z`, e ela vai inteira pro `.aresta`, um traço por
linha. É essa ordem que a IFT diferencial vai consumir: cada traço novo diz o
que entrou e o que saiu desde a última execução. O traço só entra no estágio
quando o botão solta, então a cadeia não reavalia a cada quadro do arrasto.

## IFT

O estágio `IFT` recebe um peso escalar e um estágio de sementes e devolve a
floresta de caminhos ótimos: o rótulo, o custo, a raiz de cada pixel ou a
direção do predecessor, à escolha. O motor é um só (`src/ift.h`), e cada
algoritmo da família entra com duas funções pequenas, o peso do arco e a
extensão do custo do caminho. Com custo inteiro a fila é de baldes, circular,
com tantos baldes quanto o maior peso de arco mais um, então cada operação é
O(1): a imagem de teste, 736 x 414 com 8 vizinhos, sai em uns 10 ms.

O peso é quantizado em níveis (1024 por padrão) entre o mínimo e o máximo do
estágio de entrada. O arco pode pesar o nível no destino, a média ou a soma
dos dois lados, ou a diferença absoluta, mais uma base fixa por arco, e o caminho custa o
máximo dos arcos (fmax) ou a soma (fsum). Nível no destino com fmax, sobre um
gradiente, é o watershed por marcadores; diferença com fsum e base 1 é a
distância geodésica pelo contraste.

O desempate entre pixels de mesmo custo (FIFO ou LIFO) é parâmetro porque muda
a resposta. Num platô com duas sementes, o FIFO divide pelo Voronoi e o LIFO
deixa uma semente tomar quase tudo.

A floresta fica guardada no estágio entre uma avaliação e outra. Se o peso e
os parâmetros não mudaram, só as sementes, a IFT é diferencial: as árvores das
sementes que saíram voltam a custo infinito, a fronteira delas e as sementes
novas entram na fila, e só a região afetada é refeita. Na imagem de teste, um
traço novo refaz uns 2% dos pixels, em menos de 1 ms, contra 9 ms do zero. O
recado do estágio diz quantos pixels cada execução refez.

O custo sai igual ao da IFT do zero em todo pixel, e o rótulo de cada pixel
tem sempre o custo mínimo. O que pode mudar é o rótulo na zona de empate, onde
mais de uma semente chega com o mesmo custo: a diferencial deixa o território
com quem já estava, e a do zero reparte pela ordem de chegada na fila. Com
fmax sobre fundo liso essa zona pode ser grande, então o resultado passa a
depender da ordem em que as sementes foram pintadas. Desligando `diferencial`,
toda execução é do zero e só as sementes de agora contam.

A OIFT, a IFT orientada do Miranda e Mansilla, é a terceira função de
custo do mesmo estágio, e com ela o estágio ganha uma terceira entrada, a
intensidade. O caminho custa só o peso do último arco, e o arco é sempre
medido do objeto pro fundo. O peso do arco é a soma do peso nas duas pontas,
tirado da primeira entrada (um gradiente, no uso normal), e a polaridade, de
-100 a 100, multiplica esse peso por (1 + polaridade/100) quando a intensidade
desce do objeto pro fundo e por (1 - polaridade/100) quando sobe, truncando
pra inteiro. Positiva prefere objeto claro sobre fundo escuro, e zero é a
IFT-SC, sem orientação. O rótulo 1 é o objeto e qualquer outro é fundo. O
recado do estágio mostra a energia que a OIFT maximiza, o menor peso orientado
entre os arcos que saem do objeto pro fundo. Na OIFT a execução é sempre do
zero, porque trocar o rótulo de uma árvore pode subir o custo dos filhos, que
é justamente o caso em que a diferencial simples deixa de dar o ótimo. Projeto
de antes da entrada de intensidade abre com a própria imagem de peso no lugar
dela.

Essa convenção de peso e polaridade é a da glip, a biblioteca do grupo de
pesquisa, que é a referência de implementação do aresta. Ela não é pública e
não vem no repositório. Quem tem a biblioteca liga ela no build uma vez por
máquina:

```bash
./build.sh Release --glip caminho/da/glip.tar.gz
```

O tar.gz é extraído dentro de `build/` e o caminho fica no cache do CMake, então
os builds seguintes já usam a glip; a variável `GLIP_DIR`, apontando pra uma
pasta já extraída, também serve, e `--sem-glip` desliga. Com ela, o estágio
IFT roda a da glip por padrão, nas três funções, e a caixa `usar a da glip`
troca pra nossa. Na fmax e na fsum o grafo dela é montado com os nossos pesos
de arco; o arco `soma dos dois` com base 1 é o grafo `ByWeightImage` dela, e a
diferença com base 1 é o `ByEuclideanDistance`. A glip só desempata por FIFO
e roda sempre do zero, e a OIFT dela só devolve o rótulo, então com LIFO, ou
com outra saída na OIFT, quem roda é a nossa.

`aresta comparar-glip` roda as duas nas imagens de exemplo da biblioteca, com
a OIFT em sete polaridades e a fmax e a fsum nos quatro arcos (os dois que a
glip sabe montar, montados por ela), e em 1500 casos sorteados com poucos
níveis de cinza, que é onde aparecem os empates. Conta os pixels em que
rótulo, custo ou predecessor diferem. Hoje não difere nenhum. Sem a glip, o
build e o CI usam só a implementação própria.

## Fora da família IFT

Três segmentações que não passam pelo motor, cada uma com a sua máquina, pra
servir de comparação.

`Felzenszwalb` é o Felzenszwalb-Huttenlocher: as arestas de 8 vizinhos em
ordem crescente de diferença de cor, e duas regiões se juntam quando a aresta
entre elas não passa da variação interna de nenhuma das duas mais k sobre o
tamanho. A cor vai pra sRGB de 0 a 255 antes, então o k vale o mesmo do artigo.
Num sintético de três regiões com ruído saem exatamente as três; com o
borramento de 0.8 do artigo aparecem também faixas finas ao longo dos degraus,
de cor intermediária, que é o próprio borramento criando região.

`graph cut` é o do Boykov e Jolly, resolvido com o max-flow do Boykov e
Kolmogorov (árvores de busca dos dois lados, adoção de órfãos com marca de
tempo e distância). O termo de borda é exp(-d² / 2σ²) / distância, e o regional,
pesado por lambda, é -ln da probabilidade do valor no histograma das sementes
de cada lado. O recado mostra o fluxo e a capacidade do corte que saiu, que
precisam ser iguais; o max-flow também bate com um Edmonds-Karp em 300 grafos
aleatórios. Só com o termo de borda, o corte mínimo prefere fronteira curta:
nas mesmas sementes em que a OIFT segue o caule fino até a borda da imagem, o
graph cut com σ = 0.05 em 4 vizinhos corta o caule exatamente onde a semente
acaba e fica com 8 dos 775 pixels dele. Com σ = 0.02 ele segue.

`random walker` é o do Grady: peso exp(-β d²) com as diferenças normalizadas
pela maior, um sistema esparso na laplaciana por rótulo, todos com a mesma
matriz, fatorada uma vez pelo LDLᵀ do Eigen (que vem pelo FetchContent, só os
cabeçalhos). Leva uns 360 ms na imagem de teste. Bate com a solução densa até
6e-8 numa grade pequena. Com o β = 90 do artigo ele perde o caule e vaza pra
cima da flor; com β = 1000 segue o caule inteiro. A saída pode ser o rótulo ou
a probabilidade de o passeio chegar primeiro numa semente 1.

O estágio `watershed` continua sendo o de Meyer, com linhas divisórias e
máscara, e não passa pelo motor. Comparado com a IFT por fmax nas mesmas
sementes, ele discorda em uns 100 pixels de 300 mil. Os dois são florestas
ótimas: em todo pixel, o rótulo que cada um escolheu tem o custo mínimo, e a
diferença fica só na zona de empate, onde Meyer decide pelo vizinho que vem
primeiro na hora de tirar da fila e a IFT pelo primeiro que conquistou.

## Modo bench

O bench roda a cadeia de um projeto sobre um dataset, cronometra e mede contra
o gabarito. O dataset é um arquivo de lista, um item por linha:

```
# imagem        gabarito       sementes (opcional)
img/a1.png      gt/a1.png      sem/a1.png
img/a2.png      gt/a2.png
"com espaço/a3.png" gt/a3.png
```

Os caminhos são relativos à pasta da lista. No gabarito, qualquer pixel
diferente de zero é objeto. O mapa de sementes, quando vem, substitui os traços
de todo estágio `sementes` da cadeia, com o valor de cada pixel como rótulo (1
objeto, 2 fundo, 0 nada), que é o que deixa rodar IFT, OIFT, graph cut e random
walker num dataset sem pintar imagem por imagem.

O estágio avaliado vira máscara: rótulo igual ao do objeto (1, por padrão), ou
escalar a partir de 0.5. Sai IoU, Dice e boundary F-score (borda de um lado a
até a tolerância, 2 pixels por padrão, da borda do outro), o tempo da cadeia
inteira e o do estágio com as entradas dele, e com repetições fica a mediana do
tempo. O cache da IFT é zerado antes de cada repetição, senão a diferencial
cronometraria nada.

Pela linha de comando, sem janela:

```
./aresta bench projeto.aresta lista.txt --estagio 4 --repeticoes 5 --saida resultado.csv
```

O CSV vai pra saída padrão (ou pro `--saida`), o andamento e as médias vão pro
erro padrão. Pela interface, `Ferramentas > Bench` roda a cadeia do documento
aberto sobre a lista, numa cópia, sem mexer no que está na tela, e mostra a
tabela e as médias com o botão de copiar e salvar o CSV. A análise e os gráficos
ficam pro Python.

## Grafo em arquivo

A IFT anda sobre um grafo implícito, os pixels e a vizinhança deles. Pra
estudar um algoritmo num grafo de dez vértices, ou levar o grafo de uma imagem
pra outro programa, ele precisa existir por extenso. O modelo é o da glip:
arcos dirigidos com peso inteiro, peso inteiro também no vértice, e grafo não
dirigido guardando cada aresta uma vez. O vértice tem ainda posição e rótulo,
que é a semente, com 0 pra nenhuma.

São dois formatos. O de texto, `.grafo`, é pra grafo de estudo, que se escreve
na mão e se compara em diff:

```
grafo 1
dirigido 0
# v índice x y peso rótulo
v 0 100 100 0 1
v 1 300 100 0 0
v 2 300 300 0 2
# a origem destino peso
a 0 1 4
a 1 2 1
a 0 2 5
```

A aresta é a linha `a u v w` do DIMACS, com o vértice contado a partir do 0, e
o índice do vértice vai escrito pra quem lê achar o vértice que a aresta cita.
O binário, qualquer outra extensão (`.grafob` por costume), é pra grafo de
imagem: cabeçalho e uma coluna contígua por campo, em little-endian. Grafo de
imagem guarda a grade e não guarda posição, que sai do índice do pixel. A
ordem dos arcos vai junto nos dois, porque é a ordem em que o algoritmo visita
os vizinhos e decide o empate FIFO.

```bash
./aresta grafo imagem.png imagem.grafob --raio 1.5 --arco diferenca --niveis 256
./aresta grafo imagem.grafob imagem.grafo
./aresta grafo estudo.grafo estudo.grafob
```

Da imagem, o grafo é o mesmo que o estágio IFT monta: um vértice por pixel, com
o nível da luminância de peso, e um arco por vizinho, pesado como lá. A imagem
de teste, 736 x 414 com 8 vizinhos, dá 2,4 milhões de arcos: 30 MB em binário,
lidos em 450 ms do texto e em 20 ms do binário.

## Bancada de grafo

Ferramentas > Grafo, ou `./aresta estudo.grafo`, abre a bancada: o grafo
desenhado, pra montar na mão e ver o algoritmo andar. Clique no vazio cria
vértice, arrastar move, arrastar com o botão direito de um vértice a outro liga
uma aresta com o peso escolhido, e Delete apaga o selecionado. A ferramenta de
sementes marca o rótulo do vértice. Roda do mouse aproxima, botão do meio
arrasta a vista, e círculo e forças (Fruchterman-Reingold) arrumam os vértices.

Os algoritmos são a IFT com fmax, fsum e OIFT a partir das sementes, o
caminho mínimo e o corte mínimo entre a fonte e o sumidouro marcados no
vértice selecionado, a árvore geradora mínima (Kruskal) e as componentes. A IFT
usa a mesma fila da imagem, e o grafo tirado de uma imagem, rodado como
grafo, dá a mesma floresta do estágio IFT. Na OIFT a polaridade vai nos pesos
dos arcos, como na glip: a árvore do objeto anda pelos arcos de saída e as de
fundo pelos de entrada. O corte usa o mesmo BK do graph cut.

Nas três IFT e no caminho há passo a passo: o controle de passo anda pela
ordem em que os vértices saíram da fila, com a floresta crescendo e o custo de
cada um ao lado. A floresta, o caminho e a árvore saem grifados; o corte, em
vermelho, com os dois lados pintados. Exportar SVG grava a figura como está,
com fundo branco, pra artigo. Grafo com mais de 5000 vértices roda, mas não é
desenhado.

Com a glip no build, a fmax e a OIFT rodam também pela dela (`IFT_fmax` e
`OIFT` sobre `sGraph`), e o rótulo mostrado é o dela. Ela não devolve a ordem
nem o predecessor, então o passo a passo é o da nossa, e o recado diz se as
duas bateram. O `comparar-glip` confere isso em 3000 grafos sorteados,
dirigidos ou não, com arco paralelo e laço.

## Componentes e descritores

`Ferramentas > Componentes` lista as regiões do estágio, deixa filtrar por área
ou isolar um rótulo, e mede cada uma. Com `descritores` ligado entram caixa,
centroide, perímetro, circularidade, extensão, solidez, eixos da elipse
equivalente, orientação, excentricidade e os sete invariantes de Hu. Sai em CSV
pra copiar ou salvar.

O perímetro vem do código de cadeia de oito direções: passo reto vale 1,
diagonal vale raiz de 2. Contar pixel de borda daria um número maior que o
perímetro de verdade.

A fronteira sai pelo seguimento de Moore com o critério de parada de Jacob:
voltar ao primeiro pixel não basta, porque num istmo de um pixel a volta passa
duas vezes pelo mesmo lugar. O que fecha é repetir o primeiro passo.

A região é união de quadrados unitários, então o casco convexo dela é o casco
dos cantos dos pixels, não dos centros. Sobre os centros, o casco de um quadrado
3x3 mediria 4 e a solidez daria 2.25. Retângulo alinhado dá solidez 1 exata, e
um disco digital dá 0.968, porque a escada da borda deixa mesmo um pedaço de
fora. O `scikit-image` usa outra convenção e chega em 0.98.

A circularidade passa de 1 em região de poucos pixels, onde o perímetro digital
fica curto demais pra área. A tabela mostra esse valor em amarelo: não é forma
mais redonda que um círculo, é região pequena demais pra medida valer.

Área, centroide, eixos, excentricidade, orientação e os momentos de Hu conferem
com o `regionprops` do `scikit-image`; os Hu batem em dez dígitos.

Os descritores de Fourier tratam a fronteira como sequência complexa e guardam
`|a(u)| / |a(1)|` para as dez frequências mais baixas, alternando o lado
negativo e o positivo. Sem `a(0)` some a translação, dividindo por `|a(1)|` some
a escala, e o módulo apaga rotação e ponto de partida. Antes da DFT a fronteira
é reamostrada por comprimento de arco, porque o seguimento dá um ponto por
passo e passo diagonal anda raiz de 2: sem isso uma elipse 2:1 dá 0.248 deitada
e 0.279 girada no primeiro termo. Reamostrada, dá 0.268 e 0.262, contra 0.260 da
elipse contínua. Isolando um rótulo, a janela desenha a fronteira refeita só
com os termos até `|u|` escolhido, por cima da original.

## Wavelets

O grupo `Wavelets` tem três estágios. `pirâmide` monta a gaussiana ou a
laplaciana com o binomial de cinco pontos do Burt e Adelson e mostra os níveis
no mosaico clássico, o maior à esquerda e os menores empilhados ao lado. Na
laplaciana o resumo diz quanto refazer a imagem pelos níveis erra, e o número
tem que ser zero.

`DWT` faz a transformada 2D com Haar, db2, db4 ou sym4, com extensão periódica,
e mostra as sub-bandas no arranjo de sempre. A transformada é ortogonal, então
a energia que entra é a que sai, e o resumo traz os dois totais pra conferir.
O lado é estendido por espelho até um múltiplo de 2 elevado ao número de
níveis, e por isso o mosaico pode sair uns pixels maior que a entrada. Por
padrão cada sub-banda é esticada separada pra 0 a 1, com o teto no percentil
99.5 do módulo, porque a aproximação ganha 2x por nível e apaga o resto na
tela. Desligado, sai coeficiente cru, que é o que vale exportar.

`limiar de wavelet` vai, corta os detalhes e volta, sem tocar na aproximação.
O corte é duro ou suave, e o limiar é digitado ou o universal de Donoho, com o
sigma estimado pela mediana do HH do primeiro nível. Contra ruído gaussiano de
sigma 0.05, o universal com db4 leva o RMSE de 0.0498 pra 0.0240 no duro e
0.0286 no suave.

## Filtros que preservam borda e superpixels

`bilateral`, `non-local means` e `filtro guiado` decidem o peso de cada
vizinho olhando a imagem. Em cor a diferença é medida no valor com gama, que é
onde ela bate com o olho, e a média continua no linear. O non-local means
compara pedaços em vez de pixels, e a conta vai por deslocamento, com a
distância de pedaço saindo de uma soma em caixa separável: custa uma passada
por deslocamento da busca em vez de uma por par de pedaços. O filtro guiado é o
do He, afim no guia dentro de cada janela, com a própria entrada de guia em
escalar e a luminância em cor.

Contra ruído gaussiano de sigma 0.05 na foto de teste, que começa em RMSE
0.0501, o bilateral chega em 0.0161 em 16 ms, o guiado em 0.0152 em 13 ms, e
o non-local means em 0.0115 em 362 ms. O guiado atravessa um degrau limpo sem
rampa nenhuma.

`SLIC` faz superpixels por k-médias em Lab e posição, com cada centro olhando
só a vizinhança de 2S. No fim, pedaço solto de um rótulo é colado no vizinho,
porque o grafo de regiões do marco 7 precisa de região conexa. Na foto de
teste, 400 pedidos viram 388 superpixels em 35 ms, em grade no fundo chapado e
seguindo a pétala e o talo na flor.

## Crescimento de região e divisão e fusão

`crescer região` recebe a imagem e as sementes, que é qualquer estágio de
rótulo. Cada componente conexo de semente vira uma região e cresce pela
vizinhança enquanto o pixel estiver perto da referência. A referência é a média
da semente, fixa, ou a média da região até ali, que anda junto e vaza devagar
por uma rampa suave. Numa rampa de 0 a 1 com limiar 0.1, a média fixa para em
um décimo da largura e a corrente chega perto de dois décimos. Com `manter o
rótulo da semente` ligado, sementes de mesmo rótulo saem com o mesmo rótulo,
que é o que o pincel de objeto e fundo vai querer.

`dividir e fundir` parte a imagem em quadrantes até o desvio padrão de cada
bloco ficar abaixo do limite ou o bloco chegar no tamanho mínimo, e depois
junta folhas vizinhas enquanto a união continuar passando no mesmo critério,
sempre pelo par de média mais próxima. Sem essa ordem, quem engole quem é a
ordem da varredura. As estatísticas de bloco saem de tabelas integrais, então
cada teste custa O(1).

## Notch

O estágio `notch`, no grupo `Frequência`, rejeita ou passa até quatro pares de
frequência posicionados, ideal, Butterworth ou gaussiano. O centro e o raio vêm
em ciclos pela imagem, a mesma unidade do ruído periódico, e cada centro entra
junto com o simétrico, porque o espectro de imagem real é conjugado em torno
da origem. Passar em vez de rejeitar sobra só o padrão que a rejeição tiraria.
Em escalar, o resumo lista os picos mais fortes da entrada fora da origem, que
é o que diz onde pôr o notch.

Com o ruído periódico do próprio programa, 24 por 16 ciclos e amplitude 0.2, o
notch de raio 3 leva o RMSE de 0.100 pra 0.021, e o detector acha os picos em
(23.7, 0) e (0, 16.2). O que sobra é vazamento: a FFT é radix-2, o lado é
ampliado de 736 pra 1024, e 24 ciclos não fecham período no lado ampliado. Raio
6 chega em 0.0176, levando mais da imagem junto.

## Correlação

O estágio `correlação` recebe uma imagem e um gabarito, os dois escalares, e
devolve a correlação cruzada normalizada do gabarito centrado em cada pixel.
Ela vai de -1 a 1 e não liga pro brilho nem pro contraste da janela, que é
onde a correlação crua erra: ela gosta de região clara, não de região
parecida. O gabarito costuma sair de um `recortar` da própria imagem, e os
maiores picos vão no resumo, cada um apagando em volta a área do gabarito pra
que o mesmo objeto não apareça três vezes.

O numerador é a correlação com o gabarito de média zero, e cai na FFT quando o
gabarito é grande, como na convolução. Os desvios de cada janela saem de
tabelas integrais em double. Onde o gabarito não cabe inteiro, ou onde a janela
é constante, o mapa fica em zero. Contra a conta direta bate em 2e-7, e o pico
do recorte dá 1.0 mesmo com a imagem em outro brilho e contraste.

## Textura por co-ocorrência

O estágio `co-ocorrência` conta, para um deslocamento `(dx, dy)`, quantas vezes
o nível `i` aparece com o nível `j` ao lado, e devolve a matriz L x L
normalizada como mapa, pra ver onde a massa cai. Os seis descritores do
Gonzalez vão no resumo: probabilidade máxima, correlação, contraste,
uniformidade, homogeneidade e entropia. A homogeneidade é a do livro, com
`1 + |i - j|` no denominador; o `scikit-image` usa o quadrado e dá outro número.

Por padrão os níveis cobrem de 0 a 1. Pra gradiente ou distância, que moram
fora dessa faixa, `faixa da entrada` espalha os níveis entre o mínimo e o
máximo do que entra. Numa imagem de nível único a correlação não existe, e o
resumo diz isso em vez de inventar um zero.

A matriz bate com o exemplo da documentação do `graycomatrix`, um xadrez dá
correlação -1 na horizontal e +1 na diagonal, e ruído uniforme em 8 níveis dá
contraste 10.52 contra 10.5 da conta e entropia de 6.0 bits.

## Curva

`Ferramentas > Curva` é a família de transformação de intensidade: negativo,
log, gama, alongamento linear, fatiamento, solarização. Todas saem da mesma
fórmula em `v`, com o gráfico desenhado por cima do histograma da entrada.

Isso não cabe num kernel: convolução é linear, então multiplica e soma, mas não
eleva a potência nem corta faixa.

Em cor a curva pode agir nos três canais RGB ou só na luminosidade de outro
espaço: L* do Lab, I do HSI, V do HSV ou Y do YCbCr. Nos canais, puxar o tom
também desvia a cor; uma gama 0.5 nos canais muda o matiz Lab em 0.023 rad em
média, e a mesma gama no L* sobe a luminosidade igual sem mexer no matiz.

## Distância à amostra

`distância à amostra` recebe uma imagem de cor e um rótulo marcando a amostra,
calcula a média e a covariância dela em RGB, Lab ou YCbCr, e devolve a
distância de cada pixel. Euclidiana é a esfera em volta da média; caixa é o
maior desvio por eixo, em sigmas, que é a região retangular do livro;
Mahalanobis é o elipsoide da covariância, também em sigmas. O resumo diz
quanto da imagem cai a até 1, 2 e 3, que é o que um `threshold` depois vai
cortar.

O elipsoide é o que segue amostra alongada numa direção que não é eixo. Num
aglomerado esticado na diagonal de RG, ao lado de outro compacto, a caixa de 3
sigmas engole o vizinho inteiro e o Mahalanobis deixa entrar 98 pixels de 30
mil. Na própria amostra a média de d² dá 3, que é a dimensão, e é o que a conta
diz que tem que dar.

## Projeto

`Ctrl+S` salva um `.aresta`: a cadeia inteira, o caminho da imagem e o estado
da vista. É texto, uma linha por campo, pra dar pra ler num editor e comparar
duas versões no diff.

As chaves são sem acento, porque vivem no arquivo e não mudam junto com o texto
da interface. As enumerações vão por extenso (`borda zero`, não `borda 0`),
senão inserir um valor no meio de um `enum` quebraria projeto antigo em
silêncio. Campo ausente fica no padrão, então projeto velho continua abrindo
depois que uma operação ganha parâmetro.

Se a imagem não estiver mais no lugar, o projeto abre do mesmo jeito e o
programa pergunta qual imagem anexar. A cadeia é o trabalho; o arquivo de
entrada é só onde ela apontava.

Vários arquivos abrem ao mesmo tempo, em abas, cada um com sua imagem, sua
cadeia e seu projeto. `trocar` em propriedades roda a mesma cadeia noutra
imagem, que é o jeito de comparar duas entradas no mesmo pipeline.
`./aresta projeto.aresta outra.png` faz isso direto da linha de comando.

## Exportar

`Arquivo > Exportar como` (Ctrl+E) pergunta qual estágio salvar, não só o que
está na tela, e se você quer **como aparece** (RGBA de 8 bits, com colormap,
pra figura) ou os **valores crus** (o número que o estágio carrega, sem
colormap e sem cortar).

| formato | guarda |
| --- | --- |
| PNG, JPEG, BMP, TGA | o que aparece |
| PFM | float32 exato |
| Netpbm | PGM de 16 bits |
| CSV | nove dígitos |
| NPY | abre no `numpy.load` |

`Arquivo > Exportar pipeline` monta uma folha com os estágios que você marcar,
lado a lado e com legenda embaixo de cada um, que é a figura que este README
usa logo no começo. Colunas, largura do quadro, espaço, margem e filete se
ajustam, e a prévia é a própria folha.

O fundo vai transparente, branco, claro ou escuro. O transparente sai em PNG
com alfa de verdade, pra cair num documento que já tem cor própria. Encolher
quadro usa média de área, não bilinear, que pula pixel e serrilha justo numa
figura que vai pra artigo.

## Build

Quem só quer rodar pega o AppImage na página de releases, que sai a cada tag.
Ele é compilado no Ubuntu 24.04 e roda em distribuição com glibc dessa época
pra frente. O seletor de arquivo usa o `zenity` do sistema, se existir.

```bash
chmod +x aresta-*.AppImage
./aresta-*.AppImage imagem.png
```

Pra compilar, precisa de um compilador com C++20, CMake, Ninja e SDL2:

```bash
sudo apt install build-essential cmake ninja-build libsdl2-dev libgl-dev
./build.sh Release
./aresta imagem.png
```

`./build.sh` sem argumento faz Debug. O script deixa um link simbólico `aresta`
na raiz apontando pro binário em `build/bin`.

Arquivo entra por argumento, arrastado na janela ou pelo menu. Arrastar em cima
de algo já aberto abre outra aba.

## Stack

C++20 no núcleo, SDL2 pra janela e input, Dear ImGui pra interface, OpenGL 3.3
pra desenhar, stb_image pra ler arquivo. CMake e Ninja no build.

## Estado

Feito:

- [x] buffer float32 linear, `Map<T>`, operações por pixel
- [x] cadeia tipada, com a saída de cada estágio inspecionável e cronometrada
- [x] convolução, com editor de kernel, geradores, fórmula e caminho por FFT
- [x] transformação de intensidade por fórmula, com o gráfico da curva
- [x] histograma, equalização global e local, alongamento e Otsu
- [x] filtros de ordem, casamento de histograma, planos de bit
- [x] FFT 2D, espectro centralizado e filtros no domínio da frequência
- [x] modelos de ruído com semente fixa, filtros de média e adaptativos
- [x] degradação, filtro inverso, Wiener e mínimos quadrados restritos
- [x] HSV, HSI, Lab, YCbCr e CMY, gradiente de cor e pseudo-cor
- [x] vizinhança por raio, morfologia e componentes, com filtro por área
- [x] distância exata e por chanfro, reconstrução geodésica, esqueleto,
      hit-or-miss
- [x] Canny, zero-crossings do LoG, limiar local e multi-Otsu
- [x] Hough para retas e círculos, e watershed por marcadores
- [x] redimensionar, girar, recortar, espelhar e quantizar, com interpolação
- [x] aritmética entre estágios, fios da cadeia desenhados, exibição fixável
- [x] mapa escalar e de rótulo na tela, com colormap
- [x] exportar estágio: PNG, JPEG, BMP, TGA, Netpbm, PFM, CSV, NPY
- [x] salvar e carregar projeto, com vários abertos em abas
- [x] exportar o pipeline como figura, com legenda e fundo transparente
- [x] métricas de erro entre estágios: RMSE, MAE, PSNR, SNR e SSIM
- [x] descritores de região: fronteira, código de cadeia, casco convexo,
      momentos de Hu, descritores de Fourier, e o CSV deles
- [x] textura por matriz de co-ocorrência
- [x] pirâmide gaussiana e laplaciana, DWT 2D e denoising por limiar
- [x] casamento por correlação normalizada
- [x] notch posicionado pra ruído periódico
- [x] crescimento de região e divisão e fusão
- [x] curva na luminosidade de outro espaço, segmentação por amostra de cor
- [x] morfologia com elemento não-plano e granulometria
- [x] bilateral, non-local means, filtro guiado e superpixels SLIC
- [x] pincel de sementes com histórico de traços, salvo no projeto
- [x] motor da IFT com fila de baldes, fmax e fsum, desempate FIFO ou LIFO
- [x] IFT diferencial, com a floresta guardada entre execuções
- [x] OIFT com polaridade, pixel a pixel igual à da glip
- [x] Felzenszwalb-Huttenlocher, graph cut (Boykov-Kolmogorov) e random walker
- [x] modo bench pela linha de comando e pela interface, com IoU, Dice e boundary F-score

Falta:

- [x] grafo em arquivo, em texto e binário
- [x] bancada de grafo: montar, desenhar, rodar algoritmo e exportar

Desenvolvido no Ubuntu 24.04.
