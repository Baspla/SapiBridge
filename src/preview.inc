    HWND preview{},sample{};
    std::atomic<bool> stopPreview{false};
    bool playing=false;
    static Str sampleText(const Str& lang) {
        if(lang==L"de") return L"Hallo! So klingt meine Stimme.";
        if(lang==L"ja") return L"こんにちは。私の声です。";
        if(lang==L"fr") return L"Bonjour, voici ma voix.";
        if(lang==L"es") return L"Hola, así suena mi voz.";
        if(lang==L"it") return L"Ciao, questa è la mia voce.";
        if(lang==L"pt") return L"Olá, esta é a minha voz.";
        if(lang==L"zh") return L"你好，这是我的声音。";
        if(lang==L"ko") return L"안녕하세요. 제 목소리입니다.";
        if(lang==L"ru") return L"Здравствуйте! Так звучит мой голос.";
        return L"Hello! This is how my voice sounds.";
    }
    static Str quoted(const Str& value) {
        Str result=L"\"";
        size_t slashes=0;
        for(auto c:value){
            if(c==L'\\'){++slashes;continue;}
            if(c==L'"') result.append(slashes+1,L'\\');
            result.append(slashes,L'\\');
            result+=c;
            slashes=0;
        }
        result.append(slashes*2,L'\\');
        return result+L"\"";
    }
    Str previewCommand() {
        auto& v=selected();
        require(catalog.installed(v));
        auto params=profile(v,metadata,L"Preview",text(speaker),text(language),L"preview",values);
        auto args=L"tts "+quoted(catalog.file(v).wstring())+L" -o -";
        if(params.contains("voice")) args+=L" --voice="+quoted(text(speaker));
        for(auto& item:params.at("parameters").items()){
            auto key=wide(item.key());
            std::replace(key.begin(),key.end(),L'_',L'-');
            auto& value=item.value();
            args+=L" --"+key+L"="+quoted(wide(value.is_string()?value.get<std::string>():value.dump()));
        }
        auto input=text(sample);
        return args+L" -- "+quoted(input.empty()?sampleText(text(language)):input);
    }
    std::string renderSample(const Str& cmd) {
        auto bytes=catalog.run(cmd,false,&stopPreview);
        require(bytes.size()>44 && bytes.compare(0,4,"RIFF")==0 && bytes.compare(8,4,"WAVE")==0);
        // Streaming WAV headers can contain placeholder lengths.
        DWORD size=DWORD(bytes.size()-8);
        memcpy(bytes.data()+4,&size,4);
        for(size_t p=12;p+8<=bytes.size();){
            if(bytes.compare(p,4,"data")==0){
                size=DWORD(bytes.size()-p-8);
                require(size>0);
                memcpy(bytes.data()+p+4,&size,4);
                return bytes;
            }
            DWORD n;
            memcpy(&n,bytes.data()+p+4,4);
            p+=8+size_t(n)+(n&1);
        }
        throw HRESULT(E_INVALIDARG);
    }
    void startPreview(){
        if(!saveField()) return;
        auto cmd=previewCommand();
        playing=true;
        stopPreview=false;
        for(auto h:{models,variants,download,discard,add,remove,voices,speaker,language,field,
            preset,entry,choice,flag,sample,advanced}) EnableWindow(h,FALSE);
        set(preview,L"Stop");
        set(status,L"Generating a local preview. The first request loads the model…");
        task=std::thread([this,cmd]{
            bool ok=false;
            try {
                auto wav=renderSample(cmd);
                if(!stopPreview){
                    PostMessageW(window,WM_APP+4,0,0);
                    ok=PlaySoundW(reinterpret_cast<LPCWSTR>(wav.data()),nullptr,SND_MEMORY|SND_SYNC|SND_NODEFAULT)!=0;
                }
            } catch(...) {}
            PostMessageW(window,WM_APP+3,ok,0);
        });
    }
    void finishPreview(bool ok){
        task.join();
        playing=false;
        for(auto h:{models,variants,discard,add,voices,language,entry,choice,flag,sample}) EnableWindow(h,TRUE);
        for(auto h:{preset,field,advanced}) EnableWindow(h,!fields.empty());
        EnableWindow(speaker,ComboBox_GetCount(speaker)>0);
        EnableWindow(remove,ListBox_GetCurSel(voices)>=0);
        set(preview,L"Preview");
        set(status,stopPreview?L"Preview stopped.":ok?L"Preview complete. No Windows voice was added.":
            L"Preview failed. Check the audio output, model settings and available memory.");
    }
