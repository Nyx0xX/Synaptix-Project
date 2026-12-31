// Meter-space flow. All animation runs on local phase clocks.
uniform sampler2D field : filter_linear_mipmap, repeat_enable;
uniform sampler2D drift : filter_linear_mipmap, repeat_disable;
uniform bool calm;
uniform bool crowd;
uniform float quality;
uniform float gain=1.;
uniform vec2 body=vec2(1.8,.36);
uniform float bumps_cast[81];
uniform float bumps_attack[81];
instance uniform float phase;
instance uniform vec4 clock;
instance uniform vec4 plane=vec4(0.,1.,0.,0.);
instance uniform vec3 launch=vec3(-6.,0.,0.);
instance uniform float arrival=.3;
instance uniform vec4 bend;
const bool FIRE=ELEMENT==0;
const bool WET=ELEMENT==1;
const bool TOX=ELEMENT==2;
const bool AIR=ELEMENT==3;
const vec3 CORE=FIRE?vec3(1.,.88,.51):(WET?vec3(.53,1.,1.):(TOX?vec3(.75,1.,.34):vec3(.83,.94,1.)));
const vec3 EDGE=FIRE?vec3(1.,.13,.007):(WET?vec3(.012,.32,1.):(TOX?vec3(.074,1.,.12):vec3(.19,.45,1.)));
const vec3 DEEP=FIRE?vec3(.77,.019,.002):(WET?vec3(.001,.022,.31):(TOX?vec3(.002,.24,.039):vec3(.018,.17,.72)));
varying flat int part;
varying flat vec3 rnd;
varying float weight;
varying float along;
varying float detail;
varying float edge_width;

float sat(float f){return clamp(f,0.,1.);}
float out_at(float a,float b,float x){return 1.-smoothstep(a,b,x);}
float peak(float x,float w){return out_at(0.,w,abs(x));}
float h(float p){p=fract(p*.1031); p*=p+33.33; return fract(p*(p+p));}
vec3 safe_dir(vec3 f){return f/max(.00001,length(f));}
vec3 wheel(vec3 a,vec3 b,float angle){return a*cos(angle)+b*sin(angle);}
vec3 snake(vec3 a,vec3 b,float s,float t){
	return a*(.22*sin(s*2.16-9.*t))+b*(.18*cos(s*2.26-9.*t));
}

// Path of one dragon or viper: leaves the hand, swings out to its own side and comes in at the target.
vec3 swing(vec3 a,vec3 b,vec3 off,vec3 way,vec3 cross_way,float bulge,float f,float wave){
	float arch=sin(PI*sat(f));
	return mix(a,b,f)+off*f+way*bulge*arch+cross_way*wave*arch;
}

void vertex(){
	part=int(UV2.x+.5);
	float k=UV2.y;
	float id=k+clock.z*339.+float(part)*2.;
	rnd=vec3(h(id),h(id+23.8),h(id+67.2));
	float t=clock.x,rank=clock.y,dt=t-arrival;
	float u=UV.x*2.-1.,v=UV.y;
	vec2 q=UV*2.-1.;
	bool cast=phase==0.,hit=phase==2.;
	bool flying=WET||TOX;
	vec3 origin=MODEL_MATRIX[3].xyz;
	vec3 eye=INV_VIEW_MATRIX[3].xyz-origin;
	vec3 R=INV_VIEW_MATRIX[0].xyz,U=INV_VIEW_MATRIX[1].xyz;
	vec3 Y=vec3(0.,1.,0.);
	vec3 target=Y*(body.x*.60);
	float radius=body.y;
	float lift=(rank>1.5?8.:5.7);
	vec3 muzzle=FIRE?Y*max(lift,body.x+2.6):launch+Y*1.08;
	// A high, slightly oblique air needle. Its origin never follows the caster.
	if(AIR)muzzle=target+vec3(-1.04-.25*rank,3.38+.77*rank,-.31);
	vec3 axis=target-muzzle;
	float length_m=length(axis);
	vec3 D=length_m>.001?safe_dir(axis):vec3(1.,0.,0.);
	vec3 A=safe_dir(cross(D,abs(D.y)>.96?vec3(1.,0.,0.):Y));
	vec3 B=cross(A,D);
	vec3 N=safe_dir(cross(D,eye-target));
	if(length(N)<.01)N=U;
	float spin=2.39996*k+clock.z*150.+rnd.z*.51;
	vec3 radial=wheel(A,B,spin);
	float side=mod(k,2.)*2.-1.;
	float scale=clamp(.67+radius*.92,.73,1.55);
	float clear=out_at(.039,AIR?.13:(TOX?.158:.198),dt);
	float reach=(FIRE||AIR)?target.y+.22:radius+1.66+rank*.72;
	float strike=smoothstep(flying?-.012:-.042,-.001,dt);
	float progress=flying?sat(t/max(.00001,arrival)):strike;
	vec3 offset=bend.xyz*(1.-progress)/max(.00001,1.-bend.w);
	vec3 head=mix(muzzle,target,progress)+offset;
	float arc=sat(length_m*.68);
	float dist_to_eye=length(eye-target);
	float pixel=min(.024,.00044*dist_to_eye);
	weight=cast?smoothstep(0.,.18,t)*out_at(.50,.64,t):(hit?out_at(.25,TOX?.98:.72,t):clear);
	along=v;
	detail=0.;
	edge_width=1.;
	vec3 p=target;
	if(cast){
		vec3 palm=Y*(1.22+.11*sin(t*4.));
		float pull=1.-smoothstep(.11,.58,t);
		if(part==42){
			p=palm+(R*q.x+U*q.y)*(.22+.41*(1.-pull));
		}else if(part==41){
			float a=spin+side*(v*4.8+t*8.);
			vec3 ray=vec3(cos(a),0.,sin(a));
			p=palm+ray*(.10+(.32+.53*pull)*(1.-v))+Y*((v-.81)*.96+side*.11);
			p+=U*u*.043;
			along=v*2.;
		}else{
			float s=fract(t*1.5+rnd.z);
			p=palm+radial*(1.-s)+Y*(s-.84)+(.03+.027*rnd.x)*(R*q.x+U*q.y);
			weight*=sin(PI*s);
		}
	}else if(part==49 || part==50 || part==51){
		// A suspended group of pearls. Each has a separate stream and a shared end point.
		float count=crowd?3.:(rank>1.5?7.:(rank>.5?5.:3.));
		if(part==51)k=mod(k,count);
		float live=1.-step(count,k);
		float idx=k==0.?0.:ceil(k*.5);
		float radius_x=idx*(1.04-.094*idx);
		float angle=1.38*t+.62*k;
		vec3 top=muzzle+vec3(side*radius_x*(.94+.12*sin(angle)),k==0.?-.13:-.23-idx*.51+.39*sin(angle*2.1),.53*cos(angle));
		float grow=smoothstep(.04+.036*k,.46+.038*k,t);
		float melt=smoothstep(-.08,.18,dt);
		float size=(k==0.?.475:.247+.106*rnd.z)*grow*(1.-.74*melt);
		top.y-=melt*(1.11+.36*rnd.z);
		float pulse=1.-.59*smoothstep(-.2,-.117,dt)*out_at(-.08,-.045,dt);
		if(part==49){
			detail=smoothstep(-.44,-.16,dt); // the shell opens before the melt falls
			p=top+(R*q.x*(1.+.16*detail)+U*q.y)*size*1.83*live;
			weight*=live*grow*pulse;
		}else{
			float pour=sat((dt+.39+.065*sin(k*5.)+.069)/.39);
			float stream=clamp(.05*grow+pour*pour,0.,1.);
			float drop=fract(t*(1.22+.37*rnd.x)+rnd.y);
			float f=(part==51?drop:v)*stream;
			float drip=f*(1.-f);
			p=mix(top,target,f);
			p.xz+=(top.xz*.94+vec2(.39*sin(f*9.+angle+t*4.),.44*cos(angle-f*5.)))*drip;
			p.x+=.037*sin(23.*f-19.*t+k)*sin(PI*f);
			float flux=fract(f*3.-t*4.3+sin(k*4.));
			float width=(.061+.043*rnd.y)*(.83+.38*sin(f*21.-16.*t+k))+.13*peak(v-.96,.061);
			width+=.12*peak(flux-.5,.19)+.10*peak(f-.06,.12);
			width*=out_at(.95,1.004,v); // round tip
			if(part==51){
				p+=R*(rnd.x-.5)*.56*drop;
				p+=grow*live*(.028+.057*rnd.z)*(R*q.x+U*q.y*1.84);
				weight*=smoothstep(-.48,-.29,dt);
			}else p+=R*u*(width+pixel)*live*grow;
			along=f*length_m;
			weight*=live*grow*(.39+.61*pour)*pulse;
		}
	}else if(part==40 || part==41 || part==48){
		// All stream frequencies are in metres. Short paths retain the exit point.
		float extent=progress*length_m;
		float span=(AIR?min(4.4+rank*.85,length_m):min(3.55+rank*1.26,length_m));
		if(FIRE||AIR)span=length_m;
		float tail=flying?min(extent,span):span;
		float back=tail*(1.-v);
		float ahead=reach*v*strike;
		float s=ahead-back;
		float f=sat(1.+s/max(.01,extent));
		p=head+D*s-offset*(1.-f);
		if(AIR)p=target+D*s;
		along=s;
		detail=s;
		if(TOX){p+=snake(A,B,s,t)*arc*sat(-s*.97);weight*=out_at(.22,1.42,s);}
		float width=FIRE?.33:(WET?.31:(TOX?.26:.20));
		float profile=smoothstep(0.,.24,v)*out_at(.79,1.02,v);
		if(flying && dt<-.042)profile=smoothstep(0.,.72,v);
		float twist=side*(s*(WET?5.1:3.6)-t*16.)+spin;
		if(part==40){
			p+=N*u*(width*scale*(.34+.66*profile)+pixel);
			weight*=profile;
		}else if(part==41){
			float r=(.087+.20*rnd.x)*scale;
			if(WET && k<2.){twist=s*4.6-t*17.+k*PI;r=.203;}
			if(AIR){twist=spin+.26*s;r=(.05+.019*k)*(1.+.53*max(0.,-s));}
			if(TOX){r*=.78;twist=side*1.57+spin*.12+.54*sin(2.6*s-9.*t);weight*=.72;}
			if(FIRE){r*=.77+.33*sin(7.*s+t*10.);twist=s*4.8+t*6.+spin;}
			p+=wheel(A,B,twist)*r*profile;
			p+=N*u*(pixel+((WET && k<2.)?.158:(.017+.042*rnd.y)))*(.4+.6*profile);
			weight*=profile*(.61+.39*rnd.z);
			if(FIRE && dt<-.045){
				float d=(1.-v)*(1.13+1.68*rnd.y)*(.38+.57*out_at(-.85,-.06,dt));
				p=muzzle+wheel(A,B,spin+side*(v*2.7+t*3.))*d+Y*(.54*side*d)+N*u*.082;
				weight=sin(v*PI)*smoothstep(.01,.37,t)*(out_at(-.22,-.092,dt)+strike*clear);
			}
		}else{
			p+=radial*(.18+.41*rnd.y)*scale+N*u*(pixel+.014);
			weight*=profile*peak(v-rnd.x,.42);
		}
		if(FIRE && !(part==41 && dt<-.045))weight*=smoothstep(-.045,-.012,dt);
		if(AIR)weight*=smoothstep(-.065,-.023,dt);
		if(flying)weight*=smoothstep(.0,.034,t);
	}else if(part==42){
		float size=FIRE?(.39+.88*smoothstep(.02,.72,t)):.47;
		p=FIRE?muzzle:head;
		if(AIR)p=target-D*radius;
		if(FIRE){
			weight*=smoothstep(0.,.27,t)*(1.-.954*smoothstep(-.2,-.12,dt)*out_at(-.051,-.012,dt));
			weight*=out_at(.02,.145,dt);
		}else weight*=AIR?smoothstep(-.08,-.02,dt):out_at(-.01,.085,dt);
		p+=(R*q.x+U*q.y)*size*scale;
	}else if(part==43){
		bool orbit=FIRE && !hit && k<2.;
		float phi=TAU*v+spin+t*4.;
		float r=scale*(.47+.066*k);
		if(AIR)r*=hit?1.02:(.69+.20*k);
		vec3 ax=wheel(A,B,phi);
		if(AIR)ax+=D*(.21*sin(phi+t*5.)+.13*cos(phi*2.+spin));
		vec3 center=target-D*radius;
		if(orbit){
			center=muzzle;
			r=(.42+.37*k+.27*sin(t*4.))*out_at(-.31,-.095,dt)+.34*strike;
			ax=wheel(A,safe_dir(B+Y*side*.56),phi+t*3.);
			weight*=smoothstep(.02,.36,t)*out_at(.0,.126,dt);
		}else if(hit){
			center=target+D*(radius+.31*k+t*2.3);
			r*=.64+1.7*t+.28*k;
			weight*=out_at(.045,.29,t)*(WET?.35:1.);
		}else{
			if(flying){
				center=head-D*(.19+.39*k);
				r*=.62;
				weight*=smoothstep(.01,.09,t);
			}else{
				center-=D*(AIR?(.24+.58*k):(.21*k));
				weight*=smoothstep(-.1,-.035,dt);
			}
		}
		if(TOX)r*=.56;
		if(WET)r*=(hit?.62:1.)*(1.+(hit?.05:.14)*sin(7.*phi+t*11.));
		p=center+ax*(r+u*(.026+pixel+.02*rnd.z));
		weight*=.34+.66*smoothstep(-.9,.2,sin(phi*2.1+spin));
		along=v*4.;
	}else if(part==46){
		p=target+D*(rnd.y*reach-.18)+radial*(.18+.33*rnd.y);
		if(AIR)p=target-D*(.36+2.21*rnd.y)+radial*(.27+.33*rnd.y);
		float size=(.25+.51*rnd.z)*scale;
		p+=size*(R*q.x+U*q.y);
		weight*=smoothstep(-.045,.0,dt)*(AIR?.67:.38);
	}else if(part==0){
		p=vec3(q.x,0.,q.y)*min(1.45,.87*scale);
		p.y=.041-dot(plane.xz,p.xz)/max(.2,plane.y);
		weight*=1.-plane.w;
	}else if(part==44){
		// The dorsal fan starts on the far surface on the very first hit frame.
		float len=(.64+.51*rank+1.15*rnd.x)*(1.+t*1.7);
		float spread=(.16+.63*rnd.y)*scale;
		vec3 ray=radial;
		if(AIR){
			p=vec3(.26,.06,0.)+vec3(cos(spin),0.,sin(spin))*v*min(1.26,.56*len)+Y*(1.-v)*(.29+.76*rnd.z);
		}else if(FIRE) {
			p=Y*.1+ray*(v*len*.39)+Y*(.68+1.91*rnd.y)*v*(1.25-.49*v);
		}else{
			if(WET){ray=wheel(A,B,spin+v*.85);spread*=1.43;len*=.80;}
			if(TOX){spread*=.81;len*=.68;}
			if(AIR){spread*=1.24;len*=1.14;}
			p=target+D*(radius+v*len+t*2.)+ray*spread*v;
			p.y-=WET?v*v*(.27+t*2.18):(TOX?v*v*(.46+t*2.63):0.);
			if(TOX)p+=Y*v*(.8*rnd.z-.12);
		}
		p+=N*u*(pixel+.025+.061*rnd.y)*(1.-v*.88)*(WET?2.38:(TOX?1.42:1.));
		along=v*len;
		weight*=out_at(.039,.3,t)*out_at(.54,1.,v);
	}else if(part==45){
		float a=spin+v*1.62;
		float height=body.x*(.67-v*(.43+.19*rnd.y));
		float dist=radius*(1.09+.093*sin(v*11.+spin));
		p=vec3(cos(a)*dist,height,sin(a)*dist);
		if(TOX){
			p.y-=t*t*v*.83;
			p.xz+=.039*vec2(sin(39.*v+spin),cos(28.*v+spin));
		}
		p+=R*u*(pixel+.034)*(1.-v*.68);
		weight*=out_at(.59,1.,v)*smoothstep(-.02,.15,t+.1-v*.13);
	}else if(part==47){
		p=target-D*(radius+.022);
		p+=(R*q.x+U*q.y)*scale*(.32+.68*out_at(.025,.18,t));
	}else{
		float age=hit?t:t-rnd.x*.107;
		float life=hit?sat(age/.64):sat(age/.23);
		float size=(.009+.036*rnd.y+pixel)*scale*(WET?1.67:(TOX?1.07:1.));
		if(hit){
			p=target+D*(radius+(.85+life*3.+.93*rank)*rnd.x)+radial*(.17+.74*rnd.x+life*1.38)*rnd.z;
			if(WET)p.y+=.41*rnd.y;
			if(FIRE)p=radial*(.85*rnd.y+life*.7)+Y*(.16+(1.34+life*4.)*rnd.z);
			if(AIR)p=target+D*(radius+.62*rnd.z)+radial*(.56+life)*rnd.x;
			if(TOX && rnd.z<.39)p=target+vec3(cos(spin),0.,sin(spin))*radius*1.13;
			p.y-=life*life*(AIR?.21:2.7);
			weight*=out_at(.23,1.,life);
		}else if(FIRE){
			p=muzzle+radial*(.41+1.3*rnd.y)*out_at(.0,.88,t)+Y*(rnd.z-.5)*2.;
			weight*=smoothstep(.03,.36,t)*out_at(-.24,-.09,dt);
		}else{
			p=(AIR?target:head)-D*min(progress*length_m,rnd.x*3.8)+radial*(.13+rnd.y*.34);
			weight*=AIR?smoothstep(-.065,-.02,dt):smoothstep(0.,.06,t);
		}
		p+=size*(R*q.x+U*q.y*(TOX?1.18+rnd.x*1.87:1.));
	}
	if(part>=52){
		vec3 X=vec3(1.,0.,0.),Z=vec3(0.,0.,1.);
		float count=crowd?2.:(rank>1.5?7.:(rank>.5?5.:3.));
		float live=1.-step(count,k);
		float tall=max(4.7+1.35*rank,body.x+2.3);
		weight=1.;
		// Head and body of one animal share these numbers.
		vec3 kin=vec3(h(k*3.7+clock.z*211.),h(k*5.3+clock.z*173.+9.),h(k*7.9+clock.z*131.+4.));
		if(part==52){
			// Bands round a body. Water climbs as a spout, vipers tighten, air opens to a funnel.
			float turns=TOX?2.2:(WET?1.3:1.15);
			float n=cast?3.:(TOX?(rank>1.5?2.:1.):(AIR?(rank>1.5?11.:(rank>.5?9.:8.)):(rank>1.5?5.:4.)));
			if(crowd)n=cast?1.:2.;
			float a=TAU*k/n+clock.z*9.+v*TAU*turns*(TOX && mod(k,2.)>.5?-1.:1.)+t*(TOX?3.4:(WET?10.:17.));
			float up=cast?smoothstep(0.,.3,t):smoothstep(-.03,WET?.26:.17,t);
			float high=cast?2.5:(TOX?body.x*.80:(AIR?(tall+.75)*(.86+.14*rnd.x):tall*(.66+.34*rnd.x)));
			float wide=cast?(.92-.42*v)*(1.2-.5*smoothstep(.2,.6,t)):(TOX?radius+.30+.5*out_at(0.,.24,t)-.12*v:(WET?.74+.23*sin(v*7.+k)+.62*v*v:.36+1.62*v*v+.35*v));
			if(!cast && !TOX)wide*=max(1.,radius*1.5)*(1.+.42*smoothstep(.55,1.3,t));
			if(!cast && !TOX)wide=max(wide,radius*1.15);
			vec3 round_dir=X*cos(a)+Z*sin(a);
			p=round_dir*wide+Y*(.08+v*high*up);
			if(!cast && WET){float late=max(0.,t-.62);p.y-=2.4*late*late;}
			float gauze=AIR && !cast?step(.5,mod(k,2.)):0.;
			float band=cast?.10:(TOX?.125:(WET?.20+.17*rnd.y:mix(.05+.06*rnd.y,.40+.25*rnd.y,gauze)));
			detail=gauze;
			band*=TOX && !cast?smoothstep(0.,.22,v)*(1.-.55*smoothstep(.86,1.,v)):.25+.75*sin(PI*v);
			p+=Y*u*band+round_dir*u*band*(AIR?.5:.12);
			weight=step(k,n-.5)*(cast?smoothstep(0.,.12,t)*out_at(.36,.62,t):smoothstep(-.02,.06,t)*out_at(TOX?.82:.6,TOX?1.32:1.3,t+.16*v));
			weight*=smoothstep(0.,.08,v)*out_at(AIR?.72:.86,1.,v);
			along=v*(high+wide*TAU*turns);
		}else if(part==53 || part==54){
			float a=PI*(k+.5)/count;
			vec3 S=safe_dir(cross(D,Y)+vec3(.0001,0.,0.));
			vec3 way=S*cos(a)+Y*sin(a)*1.12;
			vec3 other=safe_dir(cross(D,way));
			float bulge=(1.25+.42*rank+.45*kin.z)*clamp(length_m*.27,.42,1.15);
			float reach_b=3.1+rank*.8;
			float unit=1./max(length_m,.35);
			// They land one after the other; the first one with the damage.
			float lag=.10*k;
			float own=dt-lag*arrival;
			float mine=sat(t/max(.00001,arrival)-lag);
			float headf=mine+max(0.,own)*9.*unit;
			float f=part==54?mine:clamp(headf-(1.-v)*reach_b*unit,0.,1.);
			if(part==54)f=min(f,.985);
			vec3 off=offset/max(progress,.05);
			vec3 goal=target+way*radius*.55;
			float wave=.17*sin(f*length_m*2.1-t*15.+k*2.);
			p=swing(muzzle,goal,off,way,other,bulge,f,wave);
			float f2=f-.035;
			vec3 ahead=safe_dir(p-swing(muzzle,goal,off,way,other,bulge,f2,.17*sin(f2*length_m*2.1-t*15.+k*2.)));
			vec3 lateral=safe_dir(cross(ahead,eye-p));
			float girth=(WET?.215:.165)*(1.+(WET?.07:.16)*rank)*clamp(scale,.8,1.4);
			if(part==53){
				float swell=smoothstep(0.,.55,v)*(1.-.28*smoothstep(.8,1.,v))*(1.+.13*sin(v*reach_b*(WET?7.:3.)-t*13.));
				p+=lateral*u*(girth*swell+pixel);
				along=v*reach_b;
				weight=smoothstep(0.,.05,v)*out_at(WET?.05:.09,WET?.19:.27,own);
			}else{
				float size=girth*(WET?3.05:2.75)*(1.+.25*peak(own+.03,.09));
				p+=(lateral*q.x+ahead*(q.y+.24))*size;
				weight=out_at(.035,.13,own);
			}
			weight*=live*smoothstep(0.,.045,t-lag*arrival);
		}else if(part==55){
			// Two rows of fangs. They stand open during the flight and are shut at the contact.
			float n=crowd?4.:(rank>1.5?12.:(rank>.5?10.:8.));
			float upper=mod(k,2.)*2.-1.;
			float a=TAU*(floor(k*.5)+(upper>0.?.5:0.))/(n*.5)+clock.z*4.;
			vec3 out_dir=X*cos(a)+Z*sin(a);
			float shut=smoothstep(-.115,-.004,dt)-.16*smoothstep(.0,.05,dt)*out_at(.05,.16,dt);
			float ring_r=(radius+.92+.13*rank)*(1.-.1*shut);
			float span=max(1.3,body.x*.78)+.36*rank;
			float base_y=target.y+upper*(span+1.05*(1.-shut));
			float curve=1.-(1.-v)*(1.-v);
			p=out_dir*mix(ring_r,ring_r*(.95-.70*shut),v*v)+Y*(base_y-upper*span*curve*(.93+.12*rnd.x));
			p.y=max(p.y,.02);
			vec3 along_f=safe_dir(-out_dir*.6*v-Y*upper);
			p+=safe_dir(cross(along_f,eye-p))*u*((.150+.022*rank)*(1.-v)*(1.+.55*v)+.004)*max(1.,scale*.9);
			weight=step(k,n-.5)*smoothstep(-.21,-.09,dt)*out_at(.34,.66,dt);
			along=v*span;
		}else if(part==56){
			// Lances fall one after the other out of the eye. The first lands with the damage.
			float a=TAU*(k+.35)/count+clock.z*7.;
			count=crowd?2.:(rank>1.5?9.:(rank>.5?7.:5.));
			live=1.-step(count,k);
			float wait=.052*k;
			float own=dt-wait;
			vec3 top=Y*(tall+1.1)+(X*cos(a)+Z*sin(a))*(1.55+.28*rank);
			vec3 low=(X*cos(a+2.6)+Z*sin(a+2.6))*(.12+.38*rnd.x)*max(1.,radius*2.)+Y*.04;
			float drop_f=smoothstep(-.075,0.,own);
			float f=drop_f-(1.-v)*mix(.06,.74,drop_f)*(1.-.75*smoothstep(.03,.22,own));
			vec3 path_d=safe_dir(low-top);
			p=mix(top,low,sat(f));
			p+=safe_dir(cross(path_d,eye-p))*u*((.19+.08*rnd.y+.02*rank)*smoothstep(0.,.75,v)*out_at(.93,1.01,v)+pixel);
			along=f*length(low-top);
			weight=live*smoothstep(-.075,-.05,own)*out_at(.07,.26,own);
		}else if(part==57){
			float open=smoothstep(-.2,.02,dt)*(1.+.12*smoothstep(0.,.8,dt));
			p=(X*q.x+Z*q.y)*(2.55+.42*rank)*open+Y*(tall+1.15-.45*(1.-dot(q,q)*.5));
			weight=smoothstep(-.2,-.06,dt)*out_at(.34,.80,dt);
		}else if(part==58){
			// Curved blades of air. Each sweeps once through the target at its own angle.
			count=crowd?2.:(rank>1.5?9.:(rank>.5?7.:5.));
			live=1.-step(count,k);
			float own=t-.03-.085*k;
			float sweep=sat(own/.20);
			vec3 e1=safe_dir(X*cos(spin)+Z*sin(spin)+Y*(rnd.x-.5)*.5);
			vec3 e2=safe_dir(cross(e1,safe_dir(Y+Z*(rnd.y-.5)*1.05+X*(rnd.z-.5)*1.05)));
			float a=-2.2+3.9*sweep+(v-1.)*mix(.7,2.3,sin(PI*sat(sweep*.85)));
			float r=(1.62+.20*rank+.45*rnd.z)*max(1.,radius*1.7);
			vec3 spoke=e1*cos(a)+e2*sin(a);
			p=Y*(body.x*.5+.85+1.6*rnd.y)+spoke*r;
			p+=safe_dir(cross(e2*cos(a)-e1*sin(a),eye-p))*u*.165*sin(PI*v)*(1.+.15*rank);
			p.y=max(p.y,.05);
			along=v*2.;
			weight=live*step(0.,own)*out_at(.17,.36,own);
		}else if(part==59){
			float rise=smoothstep(-.02,.17,t);
			float fall=1.-.8*smoothstep(.62,1.2,t);
			vec3 flat_side=safe_dir(vec3(R.x,0.,R.z)+vec3(.0001,0.,0.));
			float wide=(TOX?.72+.24*sin(v*5.-t*6.)+.45*v:.52+.14*sin(v*9.-t*21.)+.55*(1.-v)*(1.-v)*(1.-v)+.34*v*v)*max(1.,radius*1.9)*(.72+.1*rank);
			p=Y*(.03+v*tall*.84*rise*fall)+flat_side*u*wide;
			along=v*tall*.84;
			weight=smoothstep(-.02,.05,t)*out_at(TOX?.85:.52,TOX?1.42:1.05,t)*out_at(.5,1.,v);
		}else if(part>=61){
			// Vipers rise out of the ground, sway, then bite down one after the other.
			count=crowd?2.:3.+rank;
			live=1.-step(count,k);
			float a=TAU*(k+.2)/count+clock.z*5.;
			float up=smoothstep(.02,.24,t-.018*k);
			float bite_at=.36+.058*k;
			float bite=smoothstep(bite_at,bite_at+.075,t)*(1.-.55*smoothstep(bite_at+.13,bite_at+.42,t));
			float sink=smoothstep(.98,1.34,t);
			vec3 d0=X*cos(a)+Z*sin(a);
			vec3 d1=X*cos(a+.55)+Z*sin(a+.55);
			vec3 d2=X*cos(a+.85)+Z*sin(a+.85);
			float high=max(2.9+.62*rank,body.x+1.1)*(.80+.40*kin.x)*up*(1.-sink);
			float wide=max(1.,radius*1.9)*(1.+.08*rank);
			float sway=.24*sin(t*7.+k*2.1);
			// Reared up like a cobra; for the bite the neck arches over and the head drives in.
			vec3 a0=d0*1.20*wide-Y*.12;
			vec3 a1=d0*(1.95+sway)*wide+Y*high*.52;
			vec3 a2=d1*mix(1.10-sway,1.75,bite)*wide+Y*high*mix(1.02,1.22,bite);
			vec3 a3=mix(d2*.92*wide+Y*high*.98,Y*(target.y+.35*(kin.y-.3)*body.x)+d2*radius*1.1,bite);
			float f=part==62?1.:v;
			float g=1.-f;
			p=a0*g*g*g+a1*3.*g*g*f+a2*3.*g*f*f+a3*f*f*f;
			vec3 ahead=safe_dir((a1-a0)*g*g+(a2-a1)*2.*g*f+(a3-a2)*f*f+Y*.0001);
			if(part==62)ahead=safe_dir(ahead*1.1+safe_dir(target-p)*(.45+bite));
			vec3 lateral=safe_dir(cross(ahead,eye-p));
			float girth=(.150+.022*rank)*max(1.,scale*.9);
			if(part==61){
				p+=lateral*u*(girth*(1.12-.34*v)*(1.+.1*sin(v*9.-t*12.))+pixel);
				along=v*high*1.35;
				weight=smoothstep(.0,.05,v);
			}else{
				p+=(lateral*q.x+ahead*(q.y+.66))*girth*2.7*(1.+.3*bite);
				weight=1.;
			}
			weight*=live*smoothstep(.02,.07,t-.018*k)*out_at(1.04,1.36,t);
		}else{
			float a=spin;
			vec3 out_dir=X*cos(a)+Z*sin(a);
			float rise=smoothstep(.02,.19,t);
			float far=(.75+.8*rnd.x+.16*rank)*(.35+1.1*sat(t*2.1));
			float top_y=tall*.80*(1.-.75*smoothstep(.62,1.2,t));
			p=Y*top_y*rise+out_dir*(.42+v*far)*max(1.,radius*1.5)+Y*(v*(.95+.5*rnd.y)-v*v*(1.15+3.9*t*t));
			p.y=max(p.y,.03);
			p+=safe_dir(cross(out_dir-Y*v,eye-p))*u*(.085+.10*rnd.z)*(1.-.62*v);
			along=v*2.+rnd.x*4.;
			weight=smoothstep(.05,.14,t)*out_at(.62,1.15,t)*out_at(.72,1.,v);
		}
	}
	// Preserve late camera cues on the CPU without paying for an invisible lance.
	if(phase==1. && clear<=0. && part<52)p=target;
	// Contract the transverse envelope on knee-high actors, preserving the flight axis.
	if(!cast && body.x<1.24 && part!=0 && part!=45 && part<52){
		float compact=clamp(body.x/1.24,.39,1.);
		vec3 diff=p-target;
		p=target+mix(D*dot(diff,D),diff,compact);
		if(hit && FIRE && part==44)p.y*=compact;
		weight*=.53+.47*compact;
	}
	weight*=clock.w*gain;
	VERTEX=(VIEW_MATRIX*vec4(origin+p,1.)).xyz;
}

void fragment(){
	vec2 q=UV*2.-1.;
	float x=abs(q.x);
	float r=length(q);
	float t=clock.x;
	float hot=calm?.47:1.;
	vec3 color=vec3(0.);
	float alpha=0.;
	if(part>=52){
		float thin=peak(q.x,1.);
		float bulk=1.-x*x;
		// Read noise only where it is used: these parts cover much of the screen up close.
		vec4 n=vec4(.5),m=vec4(.5);
		bool skull=part==54 || part==62;
		bool gusty=AIR && part!=57;
		if(skull || gusty)n=texture(field,vec2(along*.31-t*1.7,q.x*.21+rnd.z));
		if(gusty || (skull && WET) || (TOX && part==59))m=texture(field,vec2(along*.83-t*3.1,q.x*.37+rnd.x));
		if(skull){
			// Seen from above: snout to the front, brow, two slanted eyes, open jaw.
			float y=q.y;
			float shape=WET?mix(.25,.50,smoothstep(-1.,-.25,y))*(1.-.68*smoothstep(-.12,.86,y)):mix(.20,.66,smoothstep(-1.,-.34,y))*(1.-.76*smoothstep(-.30,.80,y));
			shape*=out_at(.80,.94,y);
			float skin=out_at(shape-.06,shape+.015,x)*smoothstep(-1.,-.72,y);
			float ridge=peak(x-.30*shape,.09)*skin;
			vec2 eye_q=vec2(x-shape*.55,y-.16);
			eye_q=vec2(eye_q.x*.82+eye_q.y*.57,eye_q.y*.82-eye_q.x*.57);
			float eye_l=peak(length(eye_q*vec2(2.3,1.)),.17);
			float pupil=peak(eye_q.x,.022)*eye_l;
			float fang=out_at(.0,.055,abs(x-.17-.10*(y-.62)))*smoothstep(.55,.66,y)*out_at(.80,1.,y);
			alpha=max(skin*.96,fang*.8);
			float form=sat(1.15-x/max(.05,shape))*(.55+.45*sat(.5+q.x*1.4));
			color=DEEP*(TOX?.42:1.)*skin+EDGE*skin*(.04+(TOX?.30:.40)*form+.20*n.b*form)+EDGE*(TOX?.26:.55)*ridge;
			color+=CORE*hot*(2.3*eye_l+1.35*fang+.75*peak(x-shape+.03,.05)*skin);
			color*=1.-.85*pupil;
			if(WET){
				float horn=out_at(.0,.075,abs(x-.36+.42*(y+.35)))*smoothstep(-.98,-.8,y)*out_at(-.28,-.1,y);
				float mane=smoothstep(.42,.75,m.r+m.b)*out_at(shape,shape+.42,x)*out_at(-.5,.1,y)*smoothstep(-1.,-.7,y);
				alpha=max(alpha,max(horn,mane*.45));
				color+=CORE*(1.2*horn+.42*mane);
			}
		}else if(part==55){
			// Wet bone: pale tip, dark root, one long highlight.
			float tip=smoothstep(.15,1.,UV.y);
			alpha=out_at(.80,1.,x)*smoothstep(.02,.34,UV.y);
			color=mix(DEEP*.7+EDGE*.12,CORE*.95,tip*.9)*alpha*(.30+.70*sat(bulk*(.7+.6*q.x)));
			color+=vec3(.95,1.,.80)*hot*peak(q.x-.34,.24)*(.1+tip)*alpha+EDGE*peak(x-.86,.2)*.45*alpha;
		}else if(part==57){
			float a=atan(q.y,q.x+.00001);
			float arm=.5+.5*sin(a*3.+r*9.-t*19.);
			vec4 swirl=texture(field,vec2(a*.4775+r*.7-t*1.1,r*.8));
			float disc=out_at(.55,1.,r)*smoothstep(.13,.34,r);
			float lines=smoothstep(.45,.95,arm*.62+swirl.b*.75);
			alpha=disc*(.30+.35*swirl.r);
			color=(DEEP*.55+EDGE*.42)*alpha+(EDGE*.6+CORE*.75*lines)*disc*lines;
			color+=CORE*hot*1.5*peak(r-.25,.06)*(.5+.5*arm);
		}else if(TOX && part==59){
			// Fumes that climb out of the bite.
			vec4 fume=texture(field,vec2(along*.17-t*.55,q.x*.26+rnd.z));
			float smoke=bulk*smoothstep(.22,.80,fume.r*.72+m.r*.38)*smoothstep(0.,.1,UV.y);
			alpha=.46*smoke;
			color=(DEEP*.8+EDGE*.34+CORE*.22*smoothstep(.55,.9,fume.r))*smoke;
		}else if(TOX){
			// Overlapping scales on a round body, lit from one side, with a dark zigzag on the back.
			vec2 g=vec2(asin(clamp(q.x,-.98,.98))*1.75,along*5.4);
			g.x+=.5*mod(floor(g.y),2.);
			vec2 cell=vec2(fract(g.x)-.5,fract(g.y));
			float plate=out_at(.36,.62,length(vec2(cell.x,cell.y*.62)))*(.55+.45*cell.y);
			float form=sat(bulk*(.62+.62*q.x)+.06);
			float mark=out_at(.02,.12,abs(q.x+.30*(abs(fract(along*1.1)-.5)*4.-1.))-.10);
			alpha=out_at(.86,1.,x)*(part==52 && phase==0.?.5:.95);
			color=(DEEP*.34+EDGE*form*(.07+.50*plate)*(1.-.72*mark))*alpha;
			color+=(CORE*.85*hot*peak(q.x-.38,.26)*plate+EDGE*.30*peak(x-.90,.13))*alpha;
		}else if(WET){
			vec4 run=texture(field,vec2(along*.075-t*(part==59?1.5:.9),q.x*.62+rnd.z));
			vec4 fine=run.gbra;   // the narrow bodies and bands reuse one read
			if(part>=59)fine=texture(field,vec2(along*.16-t*1.9,q.x*1.3+rnd.x));
			float foam=smoothstep(.50,.92,run.r*.62+fine.r*.42+.34*x*x);
			float form=sat(bulk*(.62+.55*q.x)+.05);
			float body_a=out_at(.72,1.,x+.24*(fine.g-.5));
			alpha=body_a*(part==59?.42:(part==60?.62:(part==52?.62:.86)));
			color=(DEEP*.75+EDGE*(.05+.46*form+.22*fine.b*form))*alpha+CORE*(.05*form+.78*foam*(.35+.65*form))*body_a;
			color+=vec3(.86,.97,1.)*hot*.80*peak(q.x-.36+.35*(run.g-.5),.13)*body_a;
		}else{
			float edge_a=part==58?peak(q.x-.35,.62):peak(q.x,.5);
			float gust=.62+.75*n.b;
			if(part==56){
				color=(EDGE*thin*.9+CORE*hot*2.2*peak(q.x,.42))*gust;
				alpha=.25*thin;
			}else{
				vec4 veil=texture(field,vec2(along*.06-t*1.3,q.x*.55+rnd.z));
				float dust=detail*bulk*smoothstep(.30,.85,veil.r*.7+m.r*.45);
				color=mix((EDGE*thin*.62+CORE*hot*(part==58?1.9:1.05)*edge_a)*gust,(EDGE*.30+CORE*.42)*dust,detail);
				alpha=mix((part==58?.32:.16)*thin,.40*dust,detail);
			}
		}
	}else if(part==49){
		vec4 lava=texture(field,q*.42+rnd.xy+vec2(.07*t,.31*t));
		float d=length(q);
		float globe=out_at(.504,.534,d);
		float rim=peak(d-.486,.068);
		float core=peak(length(q-vec2(-.13,.13)),.56);
		float spec=peak(length(q-vec2(-.177,-.215)),.14);
		float tongue=peak(d-.51+.46*(lava.r-.5),.30)*out_at(.61,1.,d);
		alpha=globe;
		color=vec3(.55,.013,.001)*globe+vec3(1.,.21,.012)*globe*(.29+core+.63*lava.b);
		color+=CORE*hot*(1.6*rim+2.6*spec+.65*core*core+.72*lava.g*globe);
		color+=EDGE*(1.68*tongue+peak(d,1.));
		// The shell splits from below: dark crust, bright lips, white melt inside.
		float tilt=(rnd.y-.5)*1.1;
		vec2 m=vec2(q.x*cos(tilt)-q.y*sin(tilt),q.x*sin(tilt)+q.y*cos(tilt));
		float open=sat((.33-m.y)*1.3);
		float seam=abs(m.x+.05*sin(m.y*17.+rnd.z*6.)+.03*sin(m.y*41.+rnd.x*9.));
		float lip=detail*open*(.21*(2.-open)+.13*(lava.r-.5));
		float gap=out_at(lip-.04,lip+.001,seam)*step(.004,lip);
		color*=1.-.50*detail*globe;
		color=mix(color,(CORE*(.95+.8*hot)+EDGE*.45*lava.b)*globe,gap*globe);
		color+=CORE*hot*1.35*peak(seam-lip,.06)*globe*detail*step(.012,lip);
	}else if(part==51){
		float drop=length(vec2(q.x*(1.+.39*q.y),q.y));
		color=EDGE*peak(drop,.96)+CORE*peak(drop,.46)*hot;
	}else if(part==50){
		vec4 lava=texture(field,vec2(along*.29-t*.65,q.x*.078+rnd.z));
		alpha=peak(q.x,.98);
		color=DEEP*alpha+EDGE*alpha*(.66+lava.b)+CORE*hot*peak(q.x+.61*(lava.r-.5),.48)*(.42+lava.g+lava.r);
	}else if(part==40){
		vec4 n=texture(field,vec2(along*.42-t*2.,q.x*.26+t*.29));
		float rough=WET?.26:(AIR?.024:.17);
		float a=abs(q.x+(n.r-.5)*rough);
		float core=peak(a,.30);
		float sheath=peak(a,.74);
		color=EDGE*sheath*(.79+n.b*.84)+CORE*core*hot*2.46+DEEP*peak(a,1.)*.68;
		if(WET){
			alpha=peak(a,.83)*.77;
			color=DEEP*alpha+.46*EDGE*sheath+CORE*(n.g+.05+core*.92)*sheath;
		}
		if(TOX){
			alpha=peak(a,.73);
			color=DEEP*alpha+EDGE*sheath*(.48+n.g)+CORE*core*1.48;
		}
	}else if(part==41 || part==48 || part==43 || part==44 || part==45){
		vec4 n=texture(field,vec2(along*.63-t*1.38,q.x*.12+rnd.z));
		float thin=peak(q.x,.96);
		float lobe=peak(q.x,.42);
		float energy=AIR?.86+.27*n.a:.33+n.b+.32*n.r;
		if(part==43)energy*=AIR?1.61:(FIRE?1.16:.54);
		if(part==41 && FIRE)energy*=1.17;
		if(part==44 && TOX)energy*=smoothstep(.09,.58,n.b+n.g);
		if(part==45)energy*=TOX?1.61:.69;
		if(part==48)energy*=.43;
		if(WET && (part==41 || part==44)){
			alpha=thin*.94;
			color=DEEP*thin+EDGE*(.14+.44*n.b)*thin+CORE*(n.g+.29*lobe+.78*peak(x-.56,.25))*thin;
			if(part==44){color*=smoothstep(.18,.63,n.r+n.b);alpha*=.68;}
		}else{
			color=(EDGE*thin+.85*CORE*hot*lobe)*energy;
		}
	}else if(part==42 || part==47){
		float sphere=out_at(.21,.28,r);
		float halo=peak(r,1.);
		float iris=peak(r-.294,.023);
		color=DEEP*halo*halo+EDGE*peak(r,.66)+CORE*(sphere*1.66+.57*iris)*hot;
		if(part==47){
			color=EDGE*halo*halo+CORE*peak(r,.29)*hot*2.32;
			color+=CORE*(peak(q.x,.028)+peak(q.y,.033))*halo*.77;
		}
		if(FIRE && part==42){
			vec4 lava=texture(field,q*.81+vec2(t*.42,t*.32));
			color+=EDGE*halo*halo*(lava.g+lava.b)*2.4+CORE*peak(q.y,.026)*halo;
			color+=vec3(.94,.041,.001)*peak(r-.43+.13*lava.r,.15)*1.36;
		}
	}else if(part==46){
		vec4 cloud=texture(drift,(floor(rnd.xy*1.99)+UV)*.5);
		alpha=cloud.a*peak(r,1.);
		color=(EDGE*.32+CORE*cloud.r)*alpha;
	}else if(part==0){
		vec4 n=texture(field,q*.6);
		alpha=peak(r,.96)*(.65+.28*n.r);
		color=EDGE*alpha*(.16+n.g)+CORE*peak(r,.39)*.31;
	}else{
		if(TOX)r=length(vec2(q.x*(1.+.54*q.y),q.y));
		float ball=out_at(.29,.82,r);
		color=mix(EDGE,CORE,rnd.y)*ball*1.83;
		if(WET||TOX){
			alpha=ball;
			color=(DEEP+EDGE*.73)*ball+CORE*(peak(r-.61,.17)+peak(length(q-vec2(.23,-.24)),.33));
		}
	}
	if(part==41 || part==43 || part==44 || part==46)color*=1./(1.+max(0.,quality-2.)*.17);
	if(part==2)color*=1./(1.+max(0.,quality-2.)*.43);
	float amount=clamp(weight,0.,1.);
	if(calm)color=min(color,vec3(.85))* .82;
	ALBEDO=max(color,vec3(0.))*amount;
	ALPHA=clamp(alpha*amount,0.,1.);
}
