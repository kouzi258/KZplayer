package com.qtmusic.link;

import org.json.JSONObject;
import java.io.IOException;

final class TrackStream extends BufferedAudioSource {
    private final Link link;
    private final String id;
    private String version;
    TrackStream(Link link, String id) {
        super(-1);
        this.link=link;
        this.id=id;
    }
    @Override boolean connected() { return !link.closed; }
    @Override byte[] fetch(long offset) throws Exception {
        JSONObject req = new JSONObject().put("op","audio").put("id",id)
            .put("length",BLOCK).put("offset",offset);
        if(version != null) req.put("version",version);
        return link.exchange(req,null,(header,in)->{
            confirmSize(header.getLong("size"));
            if(header.has("version")){
                String next=header.getString("version");
                if(version!=null && !version.equals(next))throw new IOException("Track changed");
                version=next;
            }
            int count=header.getInt("length");
            if(count<1 || count>BLOCK)throw new IOException("Invalid audio block");
            byte[] chunk = new byte[count];
            in.readFully(chunk);
            return chunk;
        });
    }
}
