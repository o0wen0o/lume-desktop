#pragma once
#include "core/calendar/calendar_date.h"
#include "core/calendar/lunar_calendar.h"
#include "core/dynamic_island/island_model.h"
#include "platform/windows/dynamic_island/island_almanac_card.h"
#include "platform/windows/text_util.h"
#include "platform/windows/widget_ui/text_fit.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lume::platform::windows {
enum class IslandCalendarStyle { Default, ChineseAlmanac };

namespace island_calendar_detail {
inline double Seconds() {
    static LARGE_INTEGER frequency = [] { LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
}
// Days since 1970-01-01 for a proleptic Gregorian date.
inline long long CivilDays(calendar::Date d) {
    const int y = d.year - (d.month <= 2 ? 1 : 0);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int doy = (153 * (d.month + (d.month > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return static_cast<long long>(era) * 146097 + doe - 719468;
}
inline int IsoWeek(calendar::Date d) {
    const int weekday = calendar::Weekday(d), iso = weekday == 0 ? 7 : weekday;
    const auto thursday = calendar::AddDays(d, 4 - iso).value_or(d);
    return (calendar::DayOfYear(thursday) - 1) / 7 + 1;
}
inline float SpringSettle(float t) {
    if (t >= 1) return 1;
    return 1 - std::exp(-6 * t) * std::cos(7 * t);
}
inline float EaseOut(float t) { t = std::clamp(t, 0.f, 1.f); return 1 - (1 - t) * (1 - t) * (1 - t); }
}  // namespace island_calendar_detail

// The Dynamic Island calendar module: a day pane (lunar date, week, weather,
// festival tags) beside a month grid, or the Chinese almanac card. Shared by
// the island and the corner clock. The owner supplies the canvas and hit list
// for each frame, forwards clicks and the wheel, and repaints every frame
// while Animating() is true.
class IslandCalendar final {
public:
    static constexpr int DayHit=900,PrevHit=940,NextHit=941,TodayHit=942,AreaHit=950;
    static constexpr float ModuleHeight=144,DefaultWidth=300;
    struct Hit { WidgetRect rect; int action; };
    struct Frame {
        WidgetCanvas& canvas;
        calendar::Date today;
        bool english = false;
        const dynamic_island::Weather& weather;
        IslandCalendarStyle style = IslandCalendarStyle::Default;
        int hover = -1;      // The hit id under the pointer.
        float slide = 0;     // Horizontal offset the owner applies around the card.
        std::vector<Hit>& hits;
    };
    // Returns true when animations are on and the owner armed its frame timer.
    std::function<bool()> startMotion;
    std::function<void()> repaint;

    void Draw(const Frame& frame, WidgetRect card, float alpha) {
        Bind(frame);
        CalendarCard(card, alpha);
        canvas_ = nullptr; hits_ = nullptr;
    }
    // The shown month and selected day return to today (each expansion).
    void Reset(calendar::Date today) { today_ = today; ResetCalendar(); }
    // A new day or new display options: lunar marks are read again.
    void Invalidate(calendar::Date today) { today_ = today; calendarInfo.clear(); almanacReading.reset(); }
    bool Animating() const { return CalendarAnimating(); }
    static bool Owns(int hit) { return hit > DayHit && hit <= AreaHit; }
    // Handles a click on one of this module's hits.
    bool Click(int hit) {
        if (hit > DayHit && hit <= DayHit + 31) { EnsureCalendar(); SelectCalendarDay({calendarYear, calendarMonth, hit - DayHit}); return true; }
        if (hit == PrevHit || hit == NextHit) { ShiftCalendarMonth(hit == NextHit ? 1 : -1); return true; }
        if (hit == TodayHit) { CalendarToday(); return true; }
        return hit == AreaHit;
    }
    // One step per gesture burst: months for the grid, days for the almanac.
    void Wheel(int delta, IslandCalendarStyle style) {
        const double now = island_calendar_detail::Seconds();
        if (now - calendarWheelAt < .28) return;
        calendarWheelAt = now;
        if (style == IslandCalendarStyle::ChineseAlmanac) {
            EnsureCalendar();
            if (const auto next = calendar::AddDays(calendarSelected, delta < 0 ? 1 : -1); next && next->year >= 1900 && next->year <= 2100)
                SelectCalendarDay(*next);
        } else ShiftCalendarMonth(delta < 0 ? 1 : -1);
    }
    static std::wstring Weekday(calendar::Date d, bool english) {
        static constexpr const wchar_t* zh[7]{L"星期日",L"星期一",L"星期二",L"星期三",L"星期四",L"星期五",L"星期六"};
        static constexpr const wchar_t* en[7]{L"Sunday",L"Monday",L"Tuesday",L"Wednesday",L"Thursday",L"Friday",L"Saturday"};
        const int index = std::clamp(calendar::Weekday(d), 0, 6);
        return english ? en[index] : zh[index];
    }
private:
    struct CalendarInfo {
        std::wstring lunarDate, mark;
        bool festival = false;
    };
    struct CalendarMotion { double start=-1; int direction=1; calendar::Date from{}; };
    void Bind(const Frame& frame) {
        canvas_ = &frame.canvas; hits_ = &frame.hits; weather_ = &frame.weather;
        if (!(frame.today == today_)) { today_ = frame.today; calendarInfo.clear(); }
        english_ = frame.english; style_ = frame.style; hover_ = frame.hover; slide_ = frame.slide;
    }
    void Repaint() { if (repaint) repaint(); }
    WidgetCanvas* canvas_ = nullptr;
    std::vector<Hit>* hits_ = nullptr;
    const dynamic_island::Weather* weather_ = nullptr;
    calendar::Date today_{};
    bool english_ = false;
    IslandCalendarStyle style_ = IslandCalendarStyle::Default;
    int hover_ = -1;
    float slide_ = 0;
    std::map<int, CalendarInfo> calendarInfo;
    calendar::Date calendarSelected{};
    std::optional<IslandAlmanacReading> almanacReading;
    int calendarYear=0,calendarMonth=0;
    CalendarMotion monthMotion,dayMotion;
    int calendarHover=-1,calendarHoverBefore=-1;
    double calendarHoverAt=-1,calendarPillAt=-1,calendarWheelAt=-1;
    bool calendarPill=false;
    static constexpr std::uint32_t CalendarRed=0xff453a;
    static constexpr double MonthSeconds=.34,DaySeconds=.32,HoverSeconds=.14,PillSeconds=.2;
    void EnsureCalendar() {
        if(calendarYear)return;
        calendarYear=today_.year;calendarMonth=today_.month;calendarSelected=today_;
    }
    void ResetCalendar() {
        calendarYear=0;EnsureCalendar();
        monthMotion.start=dayMotion.start=calendarHoverAt=calendarPillAt=-1;
        calendarHover=calendarHoverBefore=-1;calendarPill=false;
    }
    static float Progress(double start,double seconds) {
        return start<0?1.f:static_cast<float>(std::clamp((island_calendar_detail::Seconds()-start)/seconds,0.,1.));
    }
    bool CalendarAnimating() const {
        const double now=island_calendar_detail::Seconds();
        const auto live=[&](double start,double seconds){return start>=0&&now-start<seconds;};
        return live(monthMotion.start,MonthSeconds)||live(dayMotion.start,DaySeconds)||
            live(calendarHoverAt,HoverSeconds)||live(calendarPillAt,PillSeconds);
    }
    // Starts a time-based transition; the owner repaints every frame until
    // Animating() turns false. Without animations the change is immediate.
    double StartCalendarMotion() {
        if(!startMotion||!startMotion())return -1;
        return island_calendar_detail::Seconds();
    }
    void ShiftCalendarMonth(int step) {
        EnsureCalendar();
        const calendar::Date from{calendarYear,calendarMonth,1};
        int month=calendarMonth+step,year=calendarYear;
        while(month<1){month+=12;--year;}
        while(month>12){month-=12;++year;}
        if(year<1901||year>2099)return;
        calendarYear=year;calendarMonth=month;
        monthMotion={StartCalendarMotion(),step>0?1:-1,from};
        Repaint();
    }
    void SelectCalendarDay(calendar::Date day) {
        EnsureCalendar();
        if(day==calendarSelected)return;
        dayMotion={StartCalendarMotion(),day>calendarSelected?1:-1,calendarSelected};
        calendarSelected=day;
        Repaint();
    }
    void CalendarToday() {
        EnsureCalendar();
        if(calendarYear!=today_.year||calendarMonth!=today_.month){
            const calendar::Date from{calendarYear,calendarMonth,1};
            const int direction=calendar::Date{today_.year,today_.month,1}>from?1:-1;
            calendarYear=today_.year;calendarMonth=today_.month;
            monthMotion={StartCalendarMotion(),direction,from};
        }
        SelectCalendarDay(today_);
        Repaint();
    }
    // Soft round pill with optional dimmed suffix; returns its width.
    float CalendarTag(float x,float y,const std::wstring& label,const std::wstring& suffix,bool hot,float alpha) {
        auto& c=*canvas_;
        const float labelWidth=c.MeasureText(label,10.5f,WidgetTextWeight::Medium);
        const float suffixWidth=suffix.empty()?0:c.MeasureText(suffix,10.5f,WidgetTextWeight::Medium)+5;
        const float tagWidth=labelWidth+suffixWidth+16;
        c.Rounded({x,y,tagWidth,20},10,hot?CalendarRed:0xffffff,(hot?.16f:.08f)*alpha);
        c.Text(label,{x+8,y,labelWidth+2,20},10.5f,hot?0xff6961:0xffffff,alpha,WidgetTextWeight::Medium);
        if(!suffix.empty())c.Text(suffix,{x+8+labelWidth+5,y,suffixWidth,20},10.5f,0xffffff,.58f*alpha,WidgetTextWeight::Medium);
        return tagWidth;
    }
    void WeatherGlyph(float x,float y,float alpha) {
        auto& c=*canvas_;
        const int code=weather_->code;
        const bool clear=code<=1,rain=(code>=51&&code<=67)||(code>=80&&code<=82)||(code>=95&&code<=99),snow=(code>=71&&code<=77)||code==85||code==86;
        if(code<=2){
            if(weather_->isDay)c.Ellipse({x+(clear?3.f:10.f),y+(clear?0.f:-1.f),clear?14.f:10.f,clear?14.f:10.f},0xffd60a,alpha);
            else c.AnnularSector(x+(clear?10.f:16.f),y+6,0,clear?6.f:5.f,200,220,0xf2f2f7,alpha);
            if(clear)return;
        }
        const std::uint32_t cloud=rain||snow||code>=45?0xc7c7cc:0xe5e5ea;
        c.Ellipse({x+2,y+4,10,10},cloud,alpha);
        c.Ellipse({x+7,y+1,12,12},cloud,alpha);
        c.Rounded({x,y+8,21,7},3.5f,cloud,alpha);
        if(rain)for(int i=0;i<3;++i)c.Line(x+5+static_cast<float>(i)*5,y+17,x+3+static_cast<float>(i)*5,y+21,0x64d2ff,alpha,1.5f);
        if(snow)for(int i=0;i<3;++i)c.Ellipse({x+4+static_cast<float>(i)*5,y+17,3,3},0xffffff,alpha);
    }
    std::wstring CalendarWeekday(calendar::Date d) const { return Weekday(d, english_); }
    static int CalendarKey(calendar::Date d) { return d.year * 10000 + d.month * 100 + d.day; }
    const CalendarInfo& CachedCalendarInfo(calendar::Date d) {
        const int key = CalendarKey(d);
        const auto found = calendarInfo.find(key);
        if (found != calendarInfo.end()) return found->second;
        const auto lunar = calendar::LookupLunar(d);
        CalendarInfo info;
        info.lunarDate = text::Wide(lunar.lunarDate);
        if (!lunar.festivals.empty()) {
            info.mark = text::Wide(lunar.festivals.front());
            info.festival = true;
        } else if (!lunar.solarTerm.empty()) {
            info.mark = text::Wide(lunar.solarTerm);
        }
        if (calendarInfo.size() >= 256) calendarInfo.clear();
        return calendarInfo.emplace(key, std::move(info)).first->second;
    }
    std::pair<std::wstring, bool> CalendarMark(calendar::Date d) {
        const auto& info = CachedCalendarInfo(d);
        return {info.mark, info.festival};
    }
    void CalendarDayPane(calendar::Date d,float x,float y,float paneWidth,float alpha) {
        if(alpha<=.01f)return;
        auto& c=*canvas_;
        const bool isToday=d==today_;
        const auto weekday=CalendarWeekday(d);
        c.Text(isToday?(english_?L"Today · "+weekday:L"今天 · "+weekday):weekday,{x,y,paneWidth,15},11,
            isToday?CalendarRed:0xffffff,(isToday?1.f:.58f)*alpha,WidgetTextWeight::Semibold);
        c.Text(std::to_wstring(d.day),{x-1,y+14,paneWidth,48},40,0xffffff,alpha,WidgetTextWeight::Bold);
        const auto& lunar=CachedCalendarInfo(d);
        const std::wstring week=english_?L"Week "+std::to_wstring(island_calendar_detail::IsoWeek(d)):L"第"+std::to_wstring(island_calendar_detail::IsoWeek(d))+L"周";
        const std::wstring line=english_||lunar.lunarDate.empty()?week:lunar.lunarDate+L" · "+week;
        c.Text(FitWeightedText(c,line,paneWidth,10.5f,WidgetTextWeight::Normal),{x,y+62,paneWidth,15},10.5f,0xffffff,.58f*alpha);
        if(isToday&&weather_->available){
            WeatherGlyph(x,y+86,alpha);
            const auto temperature=std::to_wstring(weather_->temperature)+L"°";
            const float tw=c.MeasureText(temperature,15,WidgetTextWeight::Semibold);
            c.Text(temperature,{x+28,y+82,tw+2,22},15,0xffffff,alpha,WidgetTextWeight::Semibold);
            const float rx=x+28+tw+7,rw=std::max(1.f,x+paneWidth-rx);
            c.Text(FitWeightedText(c,weather_->condition,rw,10,WidgetTextWeight::Normal),{rx,weather_->hasRange?y+80:y+86,rw,13},10,0xffffff,.58f*alpha);
            if(weather_->hasRange)
                c.Text(std::to_wstring(weather_->low)+L"° / "+std::to_wstring(weather_->high)+L"°",{rx,y+92,rw,13},10,0xffffff,.58f*alpha);
        }
        const float tagY=y+ModuleHeight-20;
        c.PushClip({x,tagY,paneWidth+14,20});
        const auto mark=CalendarMark(d);
        if(isToday){
            if(!mark.first.empty())CalendarTag(x,tagY,(english_?L"Today · ":L"今日 · ")+mark.first,{},mark.second,alpha);
            else for(int offset=1;offset<=60;++offset){
                const auto next=calendar::AddDays(d,offset);if(!next)break;
                const auto upcoming=CalendarMark(*next);if(upcoming.first.empty())continue;
                const std::wstring when=offset==1?(english_?L"tomorrow":L"明天"):
                    english_?L"in "+std::to_wstring(offset)+L" days":std::to_wstring(offset)+L" 天后";
                CalendarTag(x,tagY,upcoming.first,when,false,alpha);
                break;
            }
        }else{
            const auto days=island_calendar_detail::CivilDays(d)-island_calendar_detail::CivilDays(today_);
            const auto count=std::to_wstring(days<0?-days:days);
            const std::wstring relative=days==1?(english_?L"Tomorrow":L"明天"):days==-1?(english_?L"Yesterday":L"昨天"):
                english_?(days>0?L"In "+count+L" days":count+L" days ago"):count+(days>0?L" 天后":L" 天前");
            float at=x;
            if(!mark.first.empty())at+=CalendarTag(at,tagY,mark.first,{},mark.second,alpha)+5;
            CalendarTag(at,tagY,relative,{},false,alpha);
        }
        c.PopClip();
    }
    void CalendarHeader(int year,int month,float x,float y,float alpha) {
        if(alpha<=.01f)return;
        static constexpr const wchar_t* zh[12]{L"一月",L"二月",L"三月",L"四月",L"五月",L"六月",L"七月",L"八月",L"九月",L"十月",L"十一月",L"十二月"};
        static constexpr const wchar_t* en[12]{L"January",L"February",L"March",L"April",L"May",L"June",L"July",L"August",L"September",L"October",L"November",L"December"};
        auto& c=*canvas_;
        const std::wstring name=english_?en[month-1]:zh[month-1];
        const float nameWidth=c.MeasureText(name,13,WidgetTextWeight::Semibold);
        c.Text(name,{x,y,nameWidth+2,20},13,0xffffff,alpha,WidgetTextWeight::Semibold);
        c.Text(std::to_wstring(year),{x+nameWidth+4,y,44,20},13,0xffffff,.34f*alpha,WidgetTextWeight::Medium);
    }
    float CalendarHoverAlpha(int id) const {
        const float t=island_calendar_detail::EaseOut(Progress(calendarHoverAt,HoverSeconds));
        if(id==calendarHover)return t;
        if(id==calendarHoverBefore)return 1-t;
        return 0;
    }
    void CalendarGrid(int year,int month,WidgetRect area,float alpha,bool interactive) {
        if(alpha<=.01f)return;
        auto& c=*canvas_;
        const int first=(calendar::Weekday({year,month,1})+6)%7,days=calendar::DaysInMonth(year,month);
        const int rows=(first+days+6)/7;
        const float cellWidth=area.width/7,cellHeight=area.height/static_cast<float>(rows);
        for(int day=1;day<=days;++day){
            const int index=first+day-1,column=index%7,row=index/7;
            const calendar::Date date{year,month,day};
            const float cx=area.x+cellWidth*(static_cast<float>(column)+.5f),cy=area.y+cellHeight*(static_cast<float>(row)+.5f)-1;
            const bool isToday=date==today_,selected=date==calendarSelected&&!isToday;
            const int id=DayHit+day;
            if(isToday)c.Ellipse({cx-9.5f,cy-9.5f,19,19},CalendarRed,alpha);
            else{
                const float hover=interactive?CalendarHoverAlpha(id):0;
                const float pop=selected?island_calendar_detail::SpringSettle(Progress(dayMotion.start,DaySeconds)):1;
                const float radius=9.5f*(.6f+.4f*std::max(selected?pop:0.f,hover));
                const float fill=std::max(selected?.2f*std::min(1.f,island_calendar_detail::EaseOut(Progress(dayMotion.start,DaySeconds))*1.2f):0.f,.1f*hover);
                if(fill>0)c.Ellipse({cx-radius,cy-radius,radius*2,radius*2},0xffffff,fill*alpha);
            }
            const bool weekend=column>=5;
            const bool past=date<today_;
            const float shade=isToday?1.f:past?.34f:weekend?.58f:.96f;
            c.Text(std::to_wstring(day),{cx-cellWidth/2,cy-8,cellWidth,16},10.5f,0xffffff,shade*alpha,
                isToday?WidgetTextWeight::Bold:WidgetTextWeight::Medium,WidgetTextAlign::Center);
            if(const auto mark=CalendarMark(date);!mark.first.empty())
                c.Ellipse({cx-1.5f,cy+7,3,3},isToday?0xffffff:mark.second?CalendarRed:0xffffff,(isToday||mark.second?1.f:.58f)*alpha);
            if(interactive)hits_->push_back({{cx-cellWidth/2,area.y+cellHeight*static_cast<float>(row),cellWidth,cellHeight},id});
        }
    }
    void CalendarCard(WidgetRect card,float alpha) {
        if(alpha<=.01f)return;
        EnsureCalendar();
        if(style_==IslandCalendarStyle::ChineseAlmanac){
            if(!almanacReading||almanacReading->date!=calendarSelected)almanacReading=ReadIslandAlmanac(calendarSelected);
            const bool sun=calendarSelected==today_&&weather_->available&&!weather_->failed;
            DrawIslandAlmanacCard(*canvas_,card,*almanacReading,sun?weather_->sunrise:L"",sun?weather_->sunset:L"",english_,alpha);
            if(calendarSelected!=today_)hits_->push_back({{card.x+51,card.y+54,106,96},TodayHit});
            hits_->push_back({card,AreaHit});
            return;
        }
        auto& c=*canvas_;
        const float paneWidth=std::min(104.f,card.width*.35f),gridX=card.x+paneWidth+14,gridWidth=card.x+card.width-gridX;
        // Hover transitions follow the shared hit id; record changes here so
        // the fade starts from the frame on which the pointer moved.
        const int hoverNow=hover_>=DayHit&&hover_<AreaHit?hover_:-1;
        if(hoverNow!=calendarHover){calendarHoverBefore=calendarHover;calendarHover=hoverNow;calendarHoverAt=StartCalendarMotion();}
        // Left: the selected day, sliding sideways when the selection changes.
        c.PushClip({card.x,card.y,paneWidth+14,card.height});
        {
            const float t=Progress(dayMotion.start,DaySeconds),slide=island_calendar_detail::SpringSettle(t),fade=island_calendar_detail::EaseOut(t);
            const float shift=static_cast<float>(dayMotion.direction)*10;
            if(t<1)CalendarDayPane(dayMotion.from,card.x-shift*fade,card.y,paneWidth,(1-fade)*alpha);
            CalendarDayPane(calendarSelected,card.x+shift*(1-slide),card.y,paneWidth,fade*alpha);
        }
        c.PopClip();
        // Right: month header, navigation and the month grid.
        const float monthT=Progress(monthMotion.start,MonthSeconds),monthSlide=island_calendar_detail::SpringSettle(monthT),monthFade=island_calendar_detail::EaseOut(monthT);
        const float monthShift=static_cast<float>(monthMotion.direction)*22;
        c.PushClip({gridX,card.y,gridWidth-46,20});
        if(monthT<1)CalendarHeader(monthMotion.from.year,monthMotion.from.month,gridX,card.y,(1-monthFade)*alpha);
        CalendarHeader(calendarYear,calendarMonth,gridX,card.y,monthFade*alpha);
        c.PopClip();
        const bool away=calendarSelected!=today_||calendarYear!=today_.year||calendarMonth!=today_.month;
        if(away!=calendarPill){calendarPill=away;calendarPillAt=StartCalendarMotion();}
        const float pillT=island_calendar_detail::EaseOut(Progress(calendarPillAt,PillSeconds)),pillShown=calendarPill?pillT:1-pillT;
        const std::wstring todayLabel=english_?L"Today":L"今天";
        const float pillWidth=c.MeasureText(todayLabel,9.5f,WidgetTextWeight::Semibold)+14;
        const float right=gridX+gridWidth;
        if(pillShown>.01f){
            const float scale=.8f+.2f*(calendarPill?island_calendar_detail::SpringSettle(Progress(calendarPillAt,PillSeconds)):1.f);
            const float pw=pillWidth*scale,ph=18*scale,px=right-46-pillWidth+(pillWidth-pw)/2,py=card.y+1+(18-ph)/2;
            const float hover=CalendarHoverAlpha(TodayHit);
            c.Rounded({px,py,pw,ph},ph/2,CalendarRed,(.14f+.1f*hover)*pillShown*alpha);
            c.Text(todayLabel,{px,py,pw,ph},9.5f*scale,CalendarRed,pillShown*alpha,WidgetTextWeight::Semibold,WidgetTextAlign::Center);
            if(calendarPill)hits_->push_back({{right-46-pillWidth,card.y,pillWidth,20},TodayHit});
        }
        for(int step=0;step<2;++step){
            const int id=step?NextHit:PrevHit;
            const float cx=right-32+static_cast<float>(step)*22,cy=card.y+10;
            const float hover=CalendarHoverAlpha(id);
            if(hover>0)c.Ellipse({cx-10,cy-10,20,20},0xffffff,.1f*hover*alpha);
            const float dir=step?1.f:-1.f;
            c.Line(cx-2*dir,cy-4,cx+2*dir,cy,0xffffff,(.58f+.42f*hover)*alpha,1.6f);
            c.Line(cx+2*dir,cy,cx-2*dir,cy+4,0xffffff,(.58f+.42f*hover)*alpha,1.6f);
            hits_->push_back({{cx-11,cy-11,22,22},id});
        }
        static constexpr const wchar_t* zhWeek=L"一二三四五六日";
        static constexpr const wchar_t* enWeek=L"MTWTFSS";
        const float cellWidth=gridWidth/7;
        for(int day=0;day<7;++day)
            c.Text(std::wstring(1,(english_?enWeek:zhWeek)[day]),{gridX+cellWidth*static_cast<float>(day),card.y+25,cellWidth,13},8.5f,
                0xffffff,.34f*alpha,WidgetTextWeight::Medium,WidgetTextAlign::Center);
        const WidgetRect area{gridX,card.y+40,gridWidth,card.height-40};
        c.PushClip(area);
        if(monthT<1){
            c.Offset(slide_-monthShift*monthFade,0);
            CalendarGrid(monthMotion.from.year,monthMotion.from.month,area,(1-monthFade)*alpha,false);
        }
        c.Offset(slide_+monthShift*(1-monthSlide),0);
        CalendarGrid(calendarYear,calendarMonth,area,monthFade*alpha,true);
        c.Offset(slide_,0);
        c.PopClip();
        hits_->push_back({card,AreaHit});
    }
};
}  // namespace lume::platform::windows
