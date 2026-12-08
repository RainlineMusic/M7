"""R7 DSP Optimizer - desktop UI. CLI shares the very same worker."""
from __future__ import annotations
import sys,os,json,queue,threading,subprocess,traceback
from pathlib import Path

def worker():
    from search import parser,run
    args=parser().parse_args(sys.argv[2:])
    if min(args.batch,args.refine_every,args.medium_count,args.native_count,args.initial_budget,args.threads)<1:
        raise ValueError('Positive settings required')
    run(args)

def launch(smoke=False):
    import tkinter as tk
    from tkinter import ttk,filedialog,messagebox
    root=tk.Tk();root.title('R7 DSP Optimizer · 3.0');root.geometry('1020x720');root.minsize(900,640)
    style=ttk.Style(root)
    if 'clam' in style.theme_names():style.theme_use('clam')
    style.configure('Title.TLabel',font=('Segoe UI',22,'bold'))
    style.configure('Metric.TLabel',font=('Segoe UI',21,'bold'))
    style.configure('Hint.TLabel',foreground='#505a69')
    style.configure('Warn.TLabel',foreground='#995923')
    root.columnconfigure(0,weight=1);root.rowconfigure(3,weight=1)
    header=ttk.Frame(root,padding=(16,12));header.grid(row=0,column=0,sticky='ew')
    ttk.Label(header,text='R7 DSP Optimizer',style='Title.TLabel').pack(anchor='w')
    ttk.Label(header,text='Автономный поиск чисто алгоритмической архитектуры · 16 / 48 / 96 кГц',style='Hint.TLabel').pack(anchor='w',pady=(3,0))
    form=ttk.LabelFrame(root,text='Проект и измерения',padding=10);form.grid(row=1,column=0,sticky='ew',padx=16)
    form.columnconfigure(1,weight=1)
    settings_path=Path(os.environ.get('LOCALAPPDATA',str(Path.home())))/'Rainline'/'R7DSPOptimizer'/'settings-v3.json'
    try:settings=json.loads(settings_path.read_text(encoding='utf-8'))
    except Exception:
        try:
            oldpath=next(p for p in (settings_path.with_name('settings-v21.json'),settings_path.with_name('settings-v2.json')) if p.is_file())
            old=json.loads(oldpath.read_text(encoding='utf-8'))
            settings={k:old[k] for k in ('data','project','threads','initial_budget') if k in old}
        except Exception:settings={}
    data=tk.StringVar(value=settings.get('data',''));project=tk.StringVar(value=settings.get('project',str(Path.home()/'R7OptimizerProject')))
    threads=tk.IntVar(value=settings.get('threads',min(6,os.cpu_count() or 6)))
    batch=tk.IntVar(value=settings.get('batch',128));budget=tk.IntVar(value=settings.get('initial_budget',1000000))
    refine=tk.IntVar(value=settings.get('refine_every',2048))
    inputs=[]
    for j,(label,v) in enumerate([('Папка с WAV / ZIP',data),('Папка проекта',project)]):
        ttk.Label(form,text=label).grid(row=j,column=0,sticky='w',padx=(0,10),pady=3)
        entry=ttk.Entry(form,textvariable=v);entry.grid(row=j,column=1,sticky='ew',pady=3);inputs.append(entry)
        def browse(var=v):
            p=filedialog.askdirectory(initialdir=var.get() if Path(var.get()).is_dir() else str(Path.home()))
            if p:var.set(p)
        b=ttk.Button(form,text='Выбрать…',command=browse);b.grid(row=j,column=2,padx=(8,0));inputs.append(b)
    options=ttk.Frame(form);options.grid(row=2,column=0,columnspan=3,sticky='ew',pady=(8,0))
    for label,v,lo,hi in [('Потоки CPU',threads,1,16),('Партия',batch,16,2048),('Начальный бюджет',budget,5,100000000),('Уточнение каждые',refine,100,1000000)]:
        ttk.Label(options,text=label).pack(side='left',padx=(0,5))
        spin=ttk.Spinbox(options,from_=lo,to=hi,textvariable=v,width=10 if hi>10000 else 5);spin.pack(side='left',padx=(0,14));inputs.append(spin)
    ttk.Label(form,text='Поиск продолжается после начального бюджета. Данные остаются на компьютере.',style='Hint.TLabel').grid(row=3,column=0,columnspan=3,sticky='w',pady=(8,0))
    dash=ttk.Frame(root,padding=(16,12));dash.grid(row=2,column=0,sticky='ew')
    for i in range(4):dash.columnconfigure(i,weight=1)
    metric_vars=[tk.StringVar(value='—') for _ in range(4)]
    for i,label in enumerate(('Варианты · 16/48 кГц','Скорость отбора / с','48k / 96k short / full','Пик Late A/B · 96 кГц')):
        cell=ttk.Frame(dash,padding=(4,5));cell.grid(row=0,column=i,sticky='ew')
        ttk.Label(cell,text=label).pack(anchor='w')
        ttk.Label(cell,textvariable=metric_vars[i],style='Metric.TLabel').pack(anchor='w')
    progress=ttk.Progressbar(dash,maximum=100,mode='determinate');progress.grid(row=1,column=0,columnspan=4,sticky='ew',pady=(8,3))
    stage=tk.StringVar(value='Выберите папки и нажмите «Запустить».')
    ttk.Label(dash,textvariable=stage,style='Hint.TLabel').grid(row=2,column=0,columnspan=4,sticky='w')
    middle=ttk.Frame(root,padding=(16,0));middle.grid(row=3,column=0,sticky='nsew')
    middle.columnconfigure(0,weight=1);middle.rowconfigure(1,weight=1)
    tree=ttk.Treeview(middle,columns=('family','count','valid','coarse','medium','native'),show='headings',height=7)
    for col,label,width in [('family','Архитектура',300),('count','48 кГц',110),('valid','Валидные',110),('coarse','Score 48k',90),('medium','96k short',90),('native','96k full',90)]:
        tree.heading(col,text=label);tree.column(col,width=width,anchor='w' if col=='family' else 'e')
    tree.grid(row=0,column=0,sticky='ew')
    for i,name in enumerate(('Независимые multitap loops','Слабосвязанные loops','FDN + feedforward + выходные AP','Вложенные all-pass','Каскадные сети','Граф связанных сетей','Адаптивная знаковая решётка')):
        tree.insert('', 'end',iid=str(i),values=(name,'—','—','—','—','—'))
    logframe=ttk.LabelFrame(middle,text='Журнал',padding=5);logframe.grid(row=1,column=0,sticky='nsew',pady=(10,0))
    logframe.rowconfigure(0,weight=1);logframe.columnconfigure(0,weight=1)
    log=tk.Text(logframe,height=7,wrap='word',font=('Consolas',10),state='disabled',background='#f5f6f8',foreground='#252a32')
    scroll=ttk.Scrollbar(logframe,command=log.yview);log.configure(yscrollcommand=scroll.set)
    log.grid(row=0,column=0,sticky='nsew');scroll.grid(row=0,column=1,sticky='ns')
    footer=ttk.Frame(root,padding=(16,10));footer.grid(row=4,column=0,sticky='ew')
    current={'process':None,'mode':None,'closing':False};events=queue.Queue()
    def append(s):
        log.configure(state='normal');log.insert('end',s+'\n')
        if int(log.index('end-1c').split('.')[0])>600:log.delete('1.0','100.0')
        log.see('end');log.configure(state='disabled')
    def config():
        vals=dict(data=data.get().strip(),project=project.get().strip(),threads=threads.get(),batch=batch.get(),initial_budget=budget.get(),refine_every=refine.get())
        if not vals['data'] or not Path(vals['data']).is_dir() or not vals['project']:raise ValueError('Укажите существующую папку измерений и папку проекта.')
        if not 1<=vals['threads']<=16 or not 16<=vals['batch']<=2048 or vals['initial_budget']<5 or vals['refine_every']<100:raise ValueError('Проверьте числовые настройки.')
        from search import project_folder
        vals['project']=str(project_folder(vals['project']))
        project.set(vals['project'])
        Path(vals['project']).mkdir(parents=True,exist_ok=True)
        settings_path.parent.mkdir(parents=True,exist_ok=True);settings_path.write_text(json.dumps(vals,ensure_ascii=False),encoding='utf-8')
        return vals
    def enable(running):
        for w in inputs:w.configure(state='disabled' if running else 'normal')
        start.configure(state='disabled' if running else 'normal')
        pause.configure(state='normal' if running and current['mode']=='search' else 'disabled')
        validate.configure(state='disabled' if running else 'normal')
    def start_worker(mode):
        if current['process'] is not None:return
        try:
            vals=config()
            if mode=='validate' and not (Path(vals['project'])/'best-candidate.json').is_file():
                raise ValueError('Пока нет кандидата, проверенного на 96 кГц.')
            if mode=='validate' and not messagebox.askyesno('Независимая проверка','Проверка заморозит текущего лидера по обучающим данным и прочитает 3.1 Late Base. Результат предназначен для финального контроля. Запустить?'):return
            command=[sys.executable]
            if not getattr(sys,'frozen',False):command += [str(Path(__file__).resolve())]
            command += ['--worker','--data',vals['data'],'--project',vals['project'],'--threads',str(vals['threads']),
                        '--batch',str(vals['batch']),'--initial-budget',str(vals['initial_budget']),'--refine-every',str(vals['refine_every'])]
            if mode=='validate':command+=['--validate']
            else:
                flag=Path(vals['project'])/'pause.request'
                if flag.exists():flag.unlink()
                command+=['--pause-prepared']
            env=os.environ.copy();env['PYTHONUTF8']='1';env['PYTHONUNBUFFERED']='1'
            proc=subprocess.Popen(command,stdout=subprocess.PIPE,stderr=subprocess.STDOUT,encoding='utf-8',errors='replace',
                                  text=True,env=env,creationflags=subprocess.CREATE_NO_WINDOW if os.name=='nt' else 0)
            current.update(process=proc,mode=mode);enable(True);stage.set('Проверка движка и исходных файлов…')
            def read():
                path=Path(vals['project'])/'session.log'
                with path.open('a',encoding='utf-8',buffering=1) as out:
                    for line in proc.stdout:
                        line=line.rstrip();out.write(line+'\n');events.put(('line',line))
                events.put(('exit',proc.wait()))
            threading.Thread(target=read,daemon=True).start()
        except Exception as e:messagebox.showerror('Не удалось запустить',str(e))
    def stop_request():
        if current['process'] is None:return
        (Path(project.get())/'pause.request').touch();stage.set('Остановка после текущей партии и сохранение checkpoint…');pause.configure(state='disabled')
    def update_status(s):
        if 'activity' in s:
            a=s['activity'];stage.set(f"Обработка {a['batch']} конфигураций · {({-1:'16 кГц screen',0:'48 кГц',1:'96 кГц short',2:'96 кГц full'})[a['stage']]} · {a['family']}")
            return
        if 'validation' in s:
            a=s['validation'];p=a['original_test_signal']['full']['peak_dbfs']
            append(f"Независимая проверка: {'PASS' if a['passes_target'] else 'цель не достигнута'}. Пик полного сигнала {p:.2f} dBFS.")
            stage.set('Независимая проверка завершена; см. validation-96k.json.');return
        metric_vars[0].set(f"{s['evaluated']:,}".replace(',',' '))
        metric_vars[1].set(f"{s['speed_per_second']:.1f}")
        metric_vars[2].set(f"{s.get('coarse_evaluated',s['evaluated'])} / {s['medium_evaluated']} / {s['native_evaluated']}")
        native=s.get('native_best')
        if native:metric_vars[3].set(f"{max(native['training_late_a']['peak_dbfs'],native['training_late_b']['peak_dbfs']):.1f} dBFS")
        else:metric_vars[3].set('—')
        progress['value']=100*sum(s['initial_completed'])/max(1,sum(s['initial_quota']))
        labels=['Отбор 48 кГц','Уточнение 96 кГц short','Полная проверка 96 кГц']
        stage.set(f"{labels[s['stage']]} · поколений уточнения: {s['cycles']} · последняя партия {s['valid']}/{s['batch']} · {s['strategy']}")
        for i,f in enumerate(s['families']):
            name=tree.item(str(i),'values')[0];scores=['—' if x is None else f'{x:.4f}' for x in f['best']]
            tree.item(str(i),values=(name,f"{f['coarse']:,}",f"{f['valid']:,}",*scores))
    def tick():
        try:
            while True:
                kind,line=events.get_nowait()
                if kind=='line':
                    if line.startswith('@'):
                        try:update_status(json.loads(line[1:]))
                        except Exception as e:append(f'Ошибка представления статуса: {e}')
                    else:append(line)
                elif kind=='exit':
                    current.update(process=None,mode=None);enable(False)
                    if line:stage.set('Ошибка — поиск остановлен, см. журнал.');append(f'Код выхода: {line}')
                    else:stage.set('Работа завершена или приостановлена. Checkpoint сохранён.')
                    if current['closing']:root.destroy();return
        except queue.Empty:pass
        root.after(150,tick)
    start=ttk.Button(footer,text='Запустить / продолжить',command=lambda:start_worker('search'));start.pack(side='left')
    pause=ttk.Button(footer,text='Пауза с сохранением',command=stop_request,state='disabled');pause.pack(side='left',padx=8)
    validate=ttk.Button(footer,text='Независимая проверка 96k',command=lambda:start_worker('validate'));validate.pack(side='left')
    def open_folder():
        p=Path(project.get())
        if p.is_dir():
            if os.name=='nt':os.startfile(str(p))
            else:subprocess.Popen(['xdg-open',str(p)])
    ttk.Button(footer,text='Папка результатов',command=open_folder).pack(side='right')
    def close():
        if current['process'] is None:root.destroy();return
        if current['mode']=='validate':
            messagebox.showinfo('Проверка выполняется','Дождитесь окончания независимой проверки.');return
        if messagebox.askyesno('Закрыть','Остановить поиск после текущей партии и закрыть окно?'):
            current['closing']=True;stop_request()
    root.protocol('WM_DELETE_WINDOW',close)
    try:
        p=Path(project.get())/'status.json'
        if p.is_file():update_status(json.loads(p.read_text(encoding='utf-8')))
    except Exception:pass
    if smoke:
        root.update_idletasks();root.update();root.destroy();print('GUI SMOKE PASS',flush=True)
    else:
        root.after(150,tick);root.mainloop()

if __name__=='__main__':
    try:
        if len(sys.argv)>1 and sys.argv[1]=='--worker':worker()
        elif len(sys.argv)>1 and sys.argv[1]=='--gui-smoke':launch(smoke=True)
        elif len(sys.argv)>1 and sys.argv[1]=='--self-test':
            from selftest import native_selftest
            from engine import Engine
            native_selftest(Engine(4))
        else:launch()
    except Exception:
        traceback.print_exc();sys.exit(1)
