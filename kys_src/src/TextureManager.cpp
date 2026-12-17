#include "TextureManager.h"
#include "GameUtil.h"
#include "RunNode.h"
#include "UIRenderer.h"
#include "filefunc.h"
#include "strfunc.h"

void TextureWarpper::setTex(Texture* t)
{
    destory();
    tex[0] = t;
    count = 1;
    loaded = true;
    Engine::getInstance()->getTextureSize(t, w, h);
}

void TextureWarpper::load()
{
    if (!loaded)
    {
        loaded = true;
        //LOG("Load texture {}, {}\n", group_info_->path, num_);
        if (group_info_->zip.opened())
        {
            tex[0] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_));
        }
        else
        {
            tex[0] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_);
        }
        if (tex[0])
        {
            count = 1;
        }
        else
        {
            for (int i = 0; i < TextureWarpper::SUB_TEXTURE_COUNT; i++)
            {
                if (group_info_->zip.opened())
                {
                    tex[i] = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_));
                }
                else
                {
                    tex[i] = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + "_" + std::to_string(i) + group_info_->ext_);
                }
                if (tex[i] == nullptr)
                {
                    count = i;
                    break;
                }
            }
        }
        Engine::getInstance()->getTextureSize(tex[0], w, h);
        for (auto t : tex)
        {
            Engine::getInstance()->setTextureAlphaMod(t, BLENDMODE_BLEND);
        }
    }
}

void TextureWarpper::createWhiteTexture()
{
    if (tex_white == nullptr)
    {
        if (group_info_->zip.opened())
        {
            tex_white = Engine::getInstance()->loadImageFromMemory(group_info_->zip.readFile(std::to_string(num_) + group_info_->ext_), 1);
        }
        else
        {
            tex_white = Engine::getInstance()->loadImage(group_info_->path + "/" + std::to_string(num_) + group_info_->ext_, 1);
        }
    }
}

void TextureWarpper::unload()
{
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i]) { Engine::destroyTexture(tex[i]); tex[i] = nullptr; }
    }
    if (tex_white) { Engine::destroyTexture(tex_white); tex_white = nullptr; }
    loaded = false;
    w = h = 0;
}

void TextureWarpper::destory()
{
    for (int i = 0; i < SUB_TEXTURE_COUNT; i++)
    {
        if (tex[i])
        {
            Engine::destroyTexture(tex[i]);
        }
    }
}

std::string TextureGroup::getFileContent(const std::string& filename)
{
    if (!inited_)
    {
        return "";
    }
    if (info_.zip.opened())
    {
        return info_.zip.readFile(filename);
    }
    else
    {
        return filefunc::readFileToString(info_.path + "/" + filename);
    }
}

void TextureGroup::init(const std::string& path, int load_from_path, int load_all)
{
    //纹理组信息
    if (!inited_)
    {
        inited_ = 1;
        info_.path = path;
        if (!load_from_path)
        {
            info_.zip.openRead(path + ".zip");
        }

        // adv_kys: for directory groups with an index.ka file, derive the
        // texture count from the index size instead of listing the directory
        // (smap has 3600+ files; listing them would need hundreds of KB).
        bool fast_count = false;
        {
            std::FILE* kf = nullptr;
            if (!info_.zip.opened())
            {
                std::string ka = info_.path + "/index.ka";
                kf = std::fopen(ka.c_str(), "rb");
            }
            if (kf)
            {
                std::fseek(kf, 0, SEEK_END);
                long sz = std::ftell(kf);
                std::fclose(kf);
                if (sz > 0)
                {
                    fast_count = true;
                    count_ = (int)(sz / 4);
                    if (filefunc::fileExist(info_.path + "/0.png")) { info_.ext_ = ".png"; }
                    else if (filefunc::fileExist(info_.path + "/0.webp")) { info_.ext_ = ".webp"; }
                }
            }
        }
        if (!fast_count)
        {
        std::vector<std::string> files;
        if (info_.zip.opened())
        {
            files = info_.zip.getFileNames();
        }
        else
        {
            files = filefunc::getFilesInPath(info_.path);
        }

        int max_num = -1;
        std::string image_ext;
        bool mixed_image_formats = false;
        for (auto& f : files)
        {
            auto ext = strfunc::toLowerCase(filefunc::getFileExt(f));
            if (ext != "png" && ext != "webp")
            {
                continue;
            }
            if (image_ext.empty())
            {
                image_ext = ext;
            }
            else if (image_ext != ext)
            {
                mixed_image_formats = true;
                break;
            }
            auto name = filefunc::getFileMainNameWithoutPath(f);
            auto nums = strfunc::findNumbers<int>(name);
            if (!nums.empty())
            {
                max_num = (std::max)(max_num, nums[0]);
            }
        }
        if (mixed_image_formats)
        {
            LOG("Texture group {} mixes PNG and WebP files; use one image format per group\n", info_.path);
            return;
        }
        if (!image_ext.empty())
        {
            info_.ext_ = "." + image_ext;
            files.clear(); files.shrink_to_fit();
        }
        count_ = (std::max)(0, max_num + 1);
        }
        {
            if (info_.zip.opened())
            {
                std::string itxt = info_.zip.readFile("index.txt");
                std::string ika = info_.zip.readFile("index.ka");
                index_kind_ = !ika.empty() ? 1 : (!itxt.empty() ? 2 : 0);
            }
            else
            {
                if (filefunc::fileExist(info_.path + "/index.ka")) { index_kind_ = 1; }
                else if (filefunc::fileExist(info_.path + "/index.txt")) { index_kind_ = 2; }
                else { index_kind_ = 0; }
            }
        }
        if (info_.zip.opened())
        {
            LOG("Load texture group from file: {}.zip, {} textures\n", info_.path, count_);
        }
        else
        {
            LOG("Load texture group from path: {}, {} textures\n", info_.path, count_);
        }
    }
    if (load_all)
    {
        for (int i = 0; i < count_; i++)
        {
            auto w = getWrapper(i);
            if (w) { w->load(); }
        }
    }
}

TextureManager::TextureManager()
{
    path_ = GameUtil::PATH() + "resource/";
}

void TextureManager::unloadGroup(const std::string& path)
{
    auto it = getInstance()->map_.find(path);
    if (it == getInstance()->map_.end()) return;
    auto& g = it->second;
    for (auto& kv : g.wrappers_)
    {
        auto* w = kv.second;
        if (w) { w->unload(); delete w; }
    }
    g.wrappers_.clear();
    g.index_kind_ = 0;
    g.inited_ = 0;
}

TextureManager::~TextureManager()
{
    for (auto& m : map_)
    {
        for (auto& kv : m.second.wrappers_)
        {
            delete kv.second;
        }
    }
}

TextureWarpper* TextureGroup::getWrapper(int idx)
{
    if (idx < 0 || idx >= count_) return nullptr;
    auto it = wrappers_.find(idx);
    if (it != wrappers_.end()) return it->second;
    auto* w = new TextureWarpper();
    int dx = 0, dy = 0;
    readOffset(idx, dx, dy);
    w->dx = dx;
    w->dy = dy;
    w->group_info_ = &info_;
    w->num_ = idx;
    wrappers_[idx] = w;
    return w;
}

void TextureGroup::readOffset(int idx, int& dx, int& dy) const
{
    dx = dy = 0;
    if (index_kind_ == 0) return;
    if (info_.zip.opened())
    {
        // dev/zip mode: read the index from the zip archive
        std::string index_ka = info_.zip.readFile("index.ka");
        if (!index_ka.empty())
        {
            size_t off = (size_t)idx * 4;
            if (off + 4 <= index_ka.size())
            {
                dx = (int16_t)((uint8_t)index_ka[off] | ((uint8_t)index_ka[off + 1] << 8));
                dy = (int16_t)((uint8_t)index_ka[off + 2] | ((uint8_t)index_ka[off + 3] << 8));
            }
            return;
        }
        std::string it = info_.zip.readFile("index.txt");
        std::string line;
        for (size_t p = 0; p < it.size(); )
        {
            size_t e = it.find('\n', p); if (e == std::string::npos) e = it.size();
            line.assign(it, p, e - p); p = e + 1;
            auto nums = strfunc::findNumbers<int>(line);
            if (nums.size() >= 3 && nums[0] == idx) { dx = nums[1]; dy = nums[2]; return; }
        }
        return;
    }
    if (index_kind_ == 1)
    {
        std::FILE* f = std::fopen((info_.path + "/index.ka").c_str(), "rb");
        if (!f) return;
        if (std::fseek(f, (long)idx * 4, SEEK_SET) == 0)
        {
            uint8_t b[4];
            if (std::fread(b, 1, 4, f) == 4)
            {
                dx = (int16_t)(b[0] | (b[1] << 8));
                dy = (int16_t)(b[2] | (b[3] << 8));
            }
        }
        std::fclose(f);
        return;
    }
    // index.txt: small text file
    std::FILE* f = std::fopen((info_.path + "/index.txt").c_str(), "rb");
    if (!f) return;
    char buf[256];
    while (std::fgets(buf, sizeof(buf), f))
    {
        auto nums = strfunc::findNumbers<int>(std::string(buf));
        if (nums.size() >= 3 && nums[0] == idx)
        {
            dx = nums[1];
            dy = nums[2];
            break;
        }
    }
    std::fclose(f);
}

TextureWarpper* TextureManager::getTexture(const std::string& path, int num)
{
    auto p = path_ + path;
    auto& v = getInstance()->map_[path];
    //纹理组信息
    if (getTextureGroupCount(path) == 0)
    {
        return nullptr;
    }
    //纹理信息
    return v.getWrapper(num);
}

int TextureManager::getTextureGroupCount(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return v.count_;
}

TextureGroup* TextureManager::getTextureGroup(const std::string& path)
{
    auto& v = getInstance()->map_[path];
    if (!v.inited_)
    {
        v.init(path_ + "/" + path, load_from_path_, load_all_);
    }
    return &v;
}

void TextureManager::renderTexture(TextureWarpper* tex, int x, int y, const RenderInfo& info, int w, int h)
{
    if (tex == nullptr) { return; }
    auto engine = Engine::getInstance();
    if (!UIRenderer::getInstance()->isExecuting()
        && engine->getRenderTarget() == engine->getMainTexture())
    {
        UIRenderer::getInstance()->drawTexture(tex, x, y, info, w, h);
        return;
    }
    tex->load();
    if (tex->tex[0] == nullptr) { return; }
    int rw = w;
    int rh = h;
    if (rw < 0)
    {
        rw = int(tex->w * info.zoom_x);
    }
    if (rh < 0)
    {
        rh = int(tex->h * info.zoom_y);
    }
    size_t i = 0;
    if (tex->count > 1)
    {
        int now = RunNode::getShowTimes();
        //此处同时模拟随机的水面和大场景的瀑布
        if (now == tex->prev_show)
        {
            //若本张图在一帧中再次出现则更换一个贴图
            i = rand() % tex->count;
        }
        else
        {
            //若本张图在一帧中首次出现则顺序贴图
            i = now % tex->count;
        }
        tex->prev_show = now;
    }

    Color c = info.c;
    c.a = info.alpha;
    Rect r = { x, y, rw, rh };
    if (info.color_v.empty() && info.brightness_v.empty())
    {
        engine->setColor(tex->tex[i], c);
        engine->renderTexture(tex->tex[i], r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
    else
    {
        engine->setColor(tex->tex[i], { 255, 255, 255, info.alpha });
        Rect r1 = { r.x - tex->dx, r.y - tex->dy, rw, rh };
        engine->renderTextureLight(tex->tex[i], nullptr, &r1, info.color_v, info.brightness_v, info.angle);
    }
    if (info.white)
    {
        tex->createWhiteTexture();
        engine->setColor(tex->tex_white, { 255, 255, 255, info.white });
        engine->renderTexture(tex->tex_white, r.x - tex->dx, r.y - tex->dy, r.w, r.h, info.angle);
    }
}
