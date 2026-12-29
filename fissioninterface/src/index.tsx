import React from 'react';
import ReactDOM from 'react-dom/client';
import './index.css';
import App from './App';

const root = ReactDOM.createRoot(document.getElementById('root')!);
let n = 0;
const mount = () => root.render(<React.StrictMode><App key={n++} /></React.StrictMode>);
declare global { interface Window { neurogrowMount?: () => void; neurogrowRemount?: () => void } }
// The simulator starts the app itself, once its pretend board is running
if (document.getElementById('sim-wait')) window.neurogrowMount = window.neurogrowRemount = mount;
else mount();
