#!/usr/bin/env python3
"""Generate regional draft materials from verified local serial evidence."""
from pathlib import Path
import hashlib
import json
import re
import shutil
from PIL import Image, ImageDraw, ImageFont
from pptx import Presentation
from pptx.util import Inches, Pt
from pptx.dml.color import RGBColor
from pptx.enum.shapes import MSO_SHAPE, MSO_CONNECTOR
from docx import Document
from docx.shared import Pt as WordPt, RGBColor as WordColor
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT = Path(__file__).resolve().parents[1]
E = ROOT / 'evidence'
D = ROOT / 'docs'
A = D / 'assets'
A.mkdir(exist_ok=True)
report = json.loads((E/'summary.json').read_text())
assert report['status'] == 'PASS'
for name, digest in report['tested_sources'].items():
    assert hashlib.sha256((ROOT/name).read_bytes()).hexdigest() == digest, name
logpath = E/'ram-demo-cpu2.log'
raw = logpath.read_text()
rows = re.findall(r'\[(first|best)\] \+(\d+) (OK|NO)\s+([.#]{16})  free=(\d+) gaps=(\d+) largest=(\d+)', raw)
assert len(rows) == 14
experiment = {'source':str(logpath.relative_to(ROOT)), 'source_sha256':hashlib.sha256(logpath.read_bytes()).hexdigest(),
 'rows':[dict(zip(('policy','request','result','bitmap','free','gaps','largest'), row)) for row in rows],
 'limits':'Controlled continuous virtual-address allocation, not physical fragmentation or general allocator performance.'}
(E/'experiments.json').write_text(json.dumps(experiment,indent=2)+'\n')
fontfile='/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf'
font=ImageFont.truetype(fontfile,22)
def capture(name,lines):
    width=max(850,max(len(s) for s in lines)*14+40)
    img=Image.new('RGB',(width,38+34*len(lines)),'white')
    draw=ImageDraw.Draw(img)
    for i,line in enumerate(lines): draw.text((18,16+34*i),line,font=font,fill='black')
    img.save(A/name)

diag=[s for s in raw.splitlines() if s.startswith(('[syscall] unsupported','[diag]'))]
capture('diag-terminal.png',diag)
mem=[s for s in raw.splitlines() if s.startswith(('[first]','[best]'))]
capture('memory-terminal.png',mem[:6])
capture('memory-reverse-terminal.png',mem[6:14])

speech=[
('第一页　项目目标', '大家好，我们的项目是 PugeZhangOS，基于 ECNU 操作系统课程框架完成，面向华东区域赛。我们的目标是把操作系统整体架构做扎实，让启动、内存、进程和文件管理形成一条完整的运行链。在这个基础上，我们增加了两个能够现场验证的改进，分别是系统调用故障诊断和内存分配策略可视化。'),
('第二页　系统怎样运行', '系统首先由 OpenSBI 引导进入内核。内核建立页表、初始化设备，创建首个进程，再启动 Shell。用户在 Shell 输入命令后，系统加载用户程序。程序需要读文件、申请内存时，通过系统调用进入内核，处理结束后返回用户态。内存管理使用物理页空闲链表和 Sv39 三级页表。进程按可运行状态扫描调度。文件通过目录、文件对象和块缓存访问磁盘。这些功能共同支撑两个实验。'),
('第三页　故障诊断', '第一个改进解决程序失败后难以定位的问题。遇到尚未支持的系统调用，内核记录进程编号、调用编号和出错位置。我们设计了三组对照。接口缺失时，有备用路径的程序继续运行，必须依赖该接口的程序失败，而使用真实 dup 接口的程序成功。退出状态依次是零、一、零。它说明看到缺失调用，还需要结合程序结果判断影响。我们借鉴了 Loupe 的研究思路，目前验证范围是自建小程序。'),
('第四页　内存分配可视化', '第二个改进把真实页表中的映射展示出来。每个格子代表一个虚拟页，点是空闲，井号是已映射。实验先留出六页和三页两个空隙，再申请三页、五页。首次适应先用大空隙，剩下的空间被分散，五页申请失败。最佳适应先用三页的小空隙，保留大空隙，五页申请成功。换一组顺序，首次适应又能表现更好。我们希望通过可以修改参数的实验，让学习者理解算法与申请顺序之间的关系。'),
('第五页　验证与后续工作', '目前完成了二十六项模拟器运行检查，以及一项开发板交叉编译。测试覆盖两种存储、单核和双核，也检查了内存释放和进程隔离。日志与源码有校验记录，可以重复运行。我们的贡献集中在诊断、对照实验和验证方式，首次适应与最佳适应采用已有算法。后续会完善实验指导、进行开发板实机验证，并按区域赛要求整理提交记录。谢谢。')]
qas=[
('这些检查从哪里来？','来自本项目 tests/run_checks.py 的本地回归。evidence/summary.json 列出全部 27 个记录，其中 26 项为 QEMU 运行，1 项为 VF2 编译。课程用例沿用教师实验，自建边界与演示测试由 Codex 辅助补充。它们不代表官方成绩。'),
('我们的创新在哪里？','基于完整课程内核增加可复现教学扩展。故障记录与应用行为放在同一对照实验中，内存图来自真实页表，并用相反申请顺序展示算法取舍。没有提出新的分配算法。'),
('错误日志有什么应用场景？','开发或移植小程序时，可以先确定哪个进程触发了哪个缺失调用，再结合退出结果检查备用路径。目前只验证可控示例，没有测量定位时间收益。'),
('是不是系统真的缺少 dup？','课程 dup 已经实现。前两组故意用未注册的 0x7fffffff 模拟接口缺失，第三组用真实 dup。Linux 验证配置也实现了 23 号 dup。'),
('日志会一直刷屏吗？','每个进程每次成功装入程序后记录首个未知调用。fork 子进程有独立额度，成功 exec 重置，失败 exec 保留。代价是同一程序后续其他缺失调用不会继续显示。'),
('这个图是画好的动画吗？','图由 QUERY 读取当前进程真实叶页表生成。映射用真实 mmap，释放用真实 munmap，程序核对映射结果和失败前后的位图。初始空隙是人为控制的实验条件。'),
('为什么六页空闲却申请不到五页？','两段三页空隙合计六页，最大连续空隙只有三页。申请需要连续虚拟地址。物理页可以分散。'),
('最佳适应一定更好吗？','结果与申请顺序有关。默认 3、5 序列中最佳适应通过全部请求，2、4、3 序列中首次适应通过全部请求。小型对照不能推导真实负载的普遍性能优势。'),
('已有内核是谁写的？','基于 ECNU 课程框架，团队和 AI 共同完成，保留基础版本快照与来源说明。本轮扩展有显著 Codex 参与。学生需要按真实记录确认贡献并亲自解释和复现。'),
('开发板已经跑起来了吗？','本轮只完成交叉编译。实机串口启动、运行及结果记录仍待完成。'),
('你们和论文有什么关系？','Loupe 提供缺失接口影响研究的思路，Wilson 等综述帮助理解分配策略与碎片。本项目实现小规模教学实验，没有复现论文工具或宣称论文级效果。'),
('下一步怎么进一步深入？','先增加更多可解释申请序列，再研究不同调用号分别限额的诊断方式。若比较速度，需要明确计时范围、重复次数和工作负载，并独立记录。')]
md='# 三分钟讲稿与答辩备注\n\n建议总时长约三分钟，实际时长由本人试讲确认。\n\n'
for title,body in speech: md+=f'## {title}\n\n{body}\n\n'
md+='## 答辩备注\n\n'
for q,a in qas: md+=f'### {q}\n\n{a}\n\n'
(D/'DEFENSE.md').write_text(md)
doc=Document()
style=doc.styles['Normal'];style.font.name='宋体';style.font.size=WordPt(11);style.font.color.rgb=WordColor(0,0,0)
style.element.rPr.rFonts.set(qn('w:eastAsia'),'宋体')
doc.add_paragraph('PugeZhangOS 华东区域赛三分钟讲稿及答辩备注')
doc.add_paragraph('按系统运行流程讲解。建议三分钟，实际时长请试讲确认。')
for title,body in speech: doc.add_paragraph(title); doc.add_paragraph(body)
doc.add_paragraph('答辩备注')
for q,a in qas: doc.add_paragraph(q);doc.add_paragraph(a)
doc.add_paragraph('数据依据为 evidence/summary.json 及原始串口日志。论文链接见 docs/SOURCES.md。')
doc.save(D/'PugeZhangOS_三分钟模拟汇报讲稿.docx')

prs=Presentation();prs.slide_width=Inches(13.333);prs.slide_height=Inches(7.5)
BLUE=RGBColor(22,54,93);BLACK=RGBColor(0,0,0)
def text(slide,x,y,w,h,content,size=23,color=BLACK):
    box=slide.shapes.add_textbox(Inches(x), Inches(y), Inches(w), Inches(h))
    tf=box.text_frame;tf.word_wrap=True
    for i,line in enumerate(content.split('\n')):
        p=tf.paragraphs[0] if i==0 else tf.add_paragraph();p.text=line;p.font.name='Microsoft YaHei';p.font.size=Pt(size);p.font.color.rgb=color
        p.space_after=Pt(12)
    return box

def slide(title,index):
    s=prs.slides.add_slide(prs.slide_layouts[6]);text(s,.55,.3,12.2,.65,title,30,BLUE)
    text(s,.55,7.08,12,.3,f'PugeZhangOS · 华东区域赛工程初稿                                      {index}/5',11,BLUE)
    s.notes_slide.notes_text_frame.text=speech[index-1][1]
    return s
s=slide('PugeZhangOS · 完整内核与可验证教学实验',1)
text(s,.7,1.35,12,1.2,'项目目标\n把内存、进程、文件与用户程序的完整运行链做扎实。',27)
text(s,.7,3,12,1.4,'已完成\nRV64 内核、多核启动、Sv39、进程与静态 ELF、文件系统、Shell。')
text(s,.7,4.8,12,1.3,'本轮扩展\n系统调用故障诊断；真实页表上的内存分配策略对照。')
text(s,.7,6.35,12,.5,'基础来源为 ECNU OSLab；沿用 GPL v2；材料为 CC-BY-SA 4.0；AI 辅助开发。',14)
s=slide('从启动到用户程序 · 系统架构',2)
# Simple aligned flow boxes, black outline and blue text.
labels=['OpenSBI\n固件','内核初始化\n页表 / 设备','首进程\nfork / exec','Shell\n用户程序']
for i,label in enumerate(labels):
    x=.65+3.2*i
    shape=s.shapes.add_shape(MSO_SHAPE.RECTANGLE,Inches(x),Inches(1.65),Inches(2.55),Inches(1.15))
    shape.fill.background();shape.line.color.rgb=BLUE;text(s,x+.08,1.78,2.4,.9,label,21,BLUE)
    if i<3:
        text(s,x+2.65,1.9,.5,.5,'→',25,BLUE)
text(s,.75,3.2,12,.8,'用户程序 → ecall → 内核服务 → 返回用户态',25,BLUE)
text(s,.75,4.3,12,2.2,'内存　物理页空闲链表；Sv39 三级页表；mmap 区间链表\n进程　扫描可运行进程；时钟抢占；fork / wait / exec\n文件　目录 → inode / 文件对象 → 块缓存 → VirtIO / RAM 盘',22)
s=slide('故障诊断 · 记录位置，同时验证程序影响',3)
text(s,.7,1.15,12,.7,'未知调用 → 记录 PID / 调用号 / PC → 返回错误 → 观察退出结果',22,BLUE)
text(s,.7,2,12,1.5,'有备用路径　退出 0　　　强依赖接口　退出 1　　　真实 dup　退出 0\n每个进程每次装入程序只记录首个未知调用，降低重复输出。',21)
s.shapes.add_picture(str(A/'diag-terminal.png'),Inches(.75),Inches(3.4),width=Inches(9.0))
text(s,.7,6.35,12,.5,'依据 Loupe（ASPLOS 2024）的对照思路；截图由本次 ram-demo-cpu2.log 原文绘制。',13)
s=slide('分配策略可视化 · 总空闲与连续空闲有区别',4)
text(s,.65,1.1,12,.8,'16 个真实虚拟页，每页 4 KiB　　. 空闲　 # 已映射',22,BLUE)
s.shapes.add_picture(str(A/'memory-terminal.png'),Inches(.7),Inches(2.05),width=Inches(9.0))
text(s,.7,4.8,12,1.2,'申请 3、5 页　首次适应成功 1/2，最佳适应成功 2/2\n申请 2、4、3 页　首次适应成功 3/3，最佳适应成功 2/3',23)
text(s,.7,6.2,12,.7,'经典算法依据 Wilson 等（1995）。图来自实际页表；结论限于这两组序列。',14)
s=slide('测试证据、增量贡献与后续工作',5)
text(s,.75,1.35,12,1.1,'本次验证\n26 项 QEMU 运行检查 + 1 项 VisionFive 2 交叉编译，全部通过。',25)
text(s,.75,2.85,12,1.2,'覆盖与证据\n双存储、单/双核、边界与进程隔离；原始日志、源码哈希与提交包。',22)
text(s,.75,4.2,12,1.25,'基础与增量\n基础为 ECNU OSLab，快照见 reference；新增诊断、页表观察及对照测试。',22)
text(s,.75,5.65,12,1.2,'后续\n本人复现实验、核对贡献与来源、实板验证、按赛区要求整理正式托管记录。',22)
prs.save(D/'PugeZhangOS_三分钟模拟汇报.pptx')
shutil.copy2(D/'PugeZhangOS_三分钟模拟汇报.pptx',ROOT/'PugeZhangOS_三分钟模拟汇报.pptx')
print('Generated five slides, plain Word, speaker notes, Q&A and evidence figures.')
